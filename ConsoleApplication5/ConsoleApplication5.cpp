// TransparentOverlay.cpp - refactored for modularity and scale with drag-to-move
#define STB_IMAGE_IMPLEMENTATION
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <iostream>
#include <chrono>
#include <thread>
#include <stb_image.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <GLFW/glfw3native.h>
#elif defined(__linux__)
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <GLFW/glfw3native.h>
#elif defined(__APPLE__)
#include <objc/objc-runtime.h>
#endif

enum class BrightnessLevel { Off, Dark, Darker };

class BrightnessStateMachine {
private:
    BrightnessLevel state = BrightnessLevel::Off;
public:
    [[nodiscard]] BrightnessLevel Current() const {
        return state;
    }
    BrightnessLevel NextState() {
        state = static_cast<BrightnessLevel>((static_cast<int>(state) + 1) % 3);
        return state;
    }
};

float GetBrightnessAlphaFor(BrightnessLevel level) {
    switch (level) {
    case BrightnessLevel::Dark:   return 0.5f;
    case BrightnessLevel::Darker: return 0.78f;
    case BrightnessLevel::Off:
    default:                      return 0.0f;
    }
}

class DragTracker {
    inline static bool dragging{};
    inline static double dragStartX{};
    inline static double dragStartY{};
    inline static int windowPosX{};
    inline static int windowPosY{};
    // Add bubble area constants (same as in Overlay class)
    static constexpr int windowW = 300;
    static constexpr int windowH = 70;
public:
    static void handleDrag(GLFWwindow* window, int button, int action, int mods) {
        if (button == GLFW_MOUSE_BUTTON_LEFT) {
            double mx, my;
            glfwGetCursorPos(window, &mx, &my);

            // Define the bubble area (same logic as in the render loop)
            const int fullScreenW = GetSystemMetrics(SM_CXSCREEN);
            const int fullScreenH = GetSystemMetrics(SM_CYSCREEN);
            const int bubbleLeft = fullScreenW - windowW - 10;
            const int bubbleTop = fullScreenH - windowH - 80;
            bool insideBubble = mx >= bubbleLeft && mx <= bubbleLeft + windowW &&
                my >= bubbleTop && my <= bubbleTop + windowH;

            if (action == GLFW_PRESS && insideBubble) { // Only start dragging if inside the bubble
                dragging = true;
                dragStartX = mx;
                dragStartY = my;
                glfwGetWindowPos(window, &windowPosX, &windowPosY);
            }
            else if (action == GLFW_RELEASE) {
                dragging = false;
            }
            std::cout << "Mouse: (" << mx << ", " << my << "), insideBubble: " << insideBubble << std::endl;
        }
    }
    static void updateDrag(GLFWwindow* window) {
        if (!dragging) return;
        double x, y;
        glfwGetCursorPos(window, &x, &y);
        int newX = windowPosX + static_cast<int>(x - dragStartX);
        int newY = windowPosY + static_cast<int>(y - dragStartY);
        glfwSetWindowPos(window, newX, newY);
        // Update windowPosX and windowPosY to prevent drift
        windowPosX = newX;
        windowPosY = newY;
    }
};

class Overlay {
    static constexpr int windowW = 300;
    static constexpr int windowH = 70;
    float currentAlpha = 1.0f;
    std::chrono::steady_clock::time_point lastMove;
    double lastX = 0, lastY = 0;
    int windowPosX = 0, windowPosY = 0;
    float fadeAlpha = 1.0f; // UI inactivity fade
    float brightnessOverlayAlpha = 0.5f; // Screen dim level

    BrightnessStateMachine brightnessState;

    const char* vertexShaderSource = R"(
    #version 330 core
    layout (location = 0) in vec2 aPos;
    layout (location = 1) in vec2 aTexCoord;
    out vec2 TexCoord;
    void main() {
        gl_Position = vec4(aPos, 0.0, 1.0);
        TexCoord = aTexCoord;
    })";

    const char* fragmentShaderSource = R"(
#version 330 core
out vec4 FragColor;
in vec2 TexCoord;

uniform sampler2D baseTexture;
uniform float alpha;

void main() {
    vec4 base = texture(baseTexture, TexCoord);
    FragColor = vec4(base.rgb, base.a * alpha);
}
)";

public:
    void ToggleOverlayBrightness() {
        const auto next = brightnessState.NextState();
        brightnessOverlayAlpha = GetBrightnessAlphaFor(next);
    }

    void drawOverlay(GLuint shaderProgram, GLuint baseTexture, GLuint dimmerTexture, GLuint fullVAO, GLuint bubbleVAO) {
        glUseProgram(shaderProgram);

        // --- Draw fullscreen dimmer ---
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, dimmerTexture);
        glUniform1i(glGetUniformLocation(shaderProgram, "baseTexture"), 0);

        glUniform1f(glGetUniformLocation(shaderProgram, "alpha"), brightnessOverlayAlpha);
        glBindVertexArray(fullVAO);
        glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);

        // --- Draw bottom-right bubble ---
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, baseTexture);
        glUniform1i(glGetUniformLocation(shaderProgram, "baseTexture"), 0);

        glUniform1f(glGetUniformLocation(shaderProgram, "alpha"), fadeAlpha);
        glBindVertexArray(bubbleVAO);
        glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
    }

    void setupQuad(GLuint& VAO, GLuint& VBO, GLuint& EBO) {
        float vertices[] = {
            -1.0f, -1.0f, 0.0f, 0.0f,
             1.0f, -1.0f, 1.0f, 0.0f,
             1.0f,  1.0f, 1.0f, 1.0f,
            -1.0f,  1.0f, 0.0f, 1.0f
        };
        unsigned int indices[] = { 0, 1, 2, 2, 3, 0 };

        glGenVertexArrays(1, &VAO);
        glGenBuffers(1, &VBO);
        glGenBuffers(1, &EBO);

        glBindVertexArray(VAO);
        glBindBuffer(GL_ARRAY_BUFFER, VBO);
        glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
        glEnableVertexAttribArray(1);
    }

    void setupBubbleQuad(GLuint& VAO, GLuint& VBO, GLuint& EBO, int screenW, int screenH) {
        float px = static_cast<float>(screenW - windowW - 10);
        float py = static_cast<float>(screenH - windowH - 80);

        float px2 = px + windowW;
        float py2 = py + windowH;

        // Convert to NDC
        float x1 = (px / screenW) * 2.0f - 1.0f;
        float x2 = (px2 / screenW) * 2.0f - 1.0f;
        float y1 = 1.0f - (py / screenH) * 2.0f;
        float y2 = 1.0f - (py2 / screenH) * 2.0f;

        float u1 = 0.0f;  // Full texture width
        float u2 = 1.0f;
        float v1 = 0.0f;  // Full texture height
        float v2 = 1.0f;

        float bubbleVertices[] = {
            x2, y1,  u2, v2,  // bottom-right
            x1, y1,  u1, v2,  // bottom-left
            x1, y2,  u1, v1,  // top-left
            x2, y2,  u2, v1   // top-right
        };

        unsigned int indices[] = { 0, 1, 2, 2, 3, 0 };

        glGenVertexArrays(1, &VAO);
        glGenBuffers(1, &VBO);
        glGenBuffers(1, &EBO);

        glBindVertexArray(VAO);
        glBindBuffer(GL_ARRAY_BUFFER, VBO);
        glBufferData(GL_ARRAY_BUFFER, sizeof(bubbleVertices), bubbleVertices, GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, EBO);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
        glEnableVertexAttribArray(1);
    }

    GLuint setupShaderProgram() {
        GLuint vertexShader = glCreateShader(GL_VERTEX_SHADER);
        glShaderSource(vertexShader, 1, &vertexShaderSource, nullptr);
        glCompileShader(vertexShader);

        GLuint fragmentShader = glCreateShader(GL_FRAGMENT_SHADER);
        glShaderSource(fragmentShader, 1, &fragmentShaderSource, nullptr);
        glCompileShader(fragmentShader);

        GLuint shaderProgram = glCreateProgram();
        glAttachShader(shaderProgram, vertexShader);
        glAttachShader(shaderProgram, fragmentShader);
        glLinkProgram(shaderProgram);

        glDeleteShader(vertexShader);
        glDeleteShader(fragmentShader);
        return shaderProgram;
    }

    GLuint loadTexture(const char* path, bool generateSolidColor = false, int width = 0, int height = 0, int solidColorR = 128, int solidColorG = 128, int solidColorB = 128, int solidColorA = 255) {
        GLuint texture;
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        if (generateSolidColor) {
            // Use provided dimensions if specified, otherwise fall back to screen dimensions
            int texWidth = (width > 0) ? width : GetSystemMetrics(SM_CXSCREEN);
            int texHeight = (height > 0) ? height : GetSystemMetrics(SM_CYSCREEN);
            std::vector<unsigned char> data(texWidth * texHeight * 4);
            for (int i = 0; i < texWidth * texHeight; ++i) {
                data[i * 4 + 0] = solidColorR; // R
                data[i * 4 + 1] = solidColorG; // G
                data[i * 4 + 2] = solidColorB; // B
                data[i * 4 + 3] = solidColorA; // A
            }
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, texWidth, texHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
            glGenerateMipmap(GL_TEXTURE_2D);
            std::cout << "Generated solid color texture: " << texWidth << "x" << texHeight << ", color=("
                << solidColorR << "," << solidColorG << "," << solidColorB << "," << solidColorA << ")\n";
        }
        else {
            int texWidth, texHeight, channels;
            stbi_set_flip_vertically_on_load(false);
            unsigned char* data = stbi_load(path, &texWidth, &texHeight, &channels, STBI_rgb_alpha);
            if (data) {
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, texWidth, texHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
                glGenerateMipmap(GL_TEXTURE_2D);
            }
            else {
                std::cerr << "Failed to load texture\n";
            }
            std::cout << "Loaded " << path << ": " << texWidth << "x" << texHeight << ", channels=" << channels << "\n";
            for (int i = 0; i < std::min(texWidth * texHeight, 10); ++i) {
                std::cout << "Pixel[" << i << "] = "
                    << (int)data[i * 4 + 0] << ", "
                    << (int)data[i * 4 + 1] << ", "
                    << (int)data[i * 4 + 2] << ", "
                    << (int)data[i * 4 + 3] << "\n";
            }
            stbi_image_free(data);
        }
        return texture;
    }

    void updateAlpha() {
        double x, y;
        glfwGetCursorPos(glfwGetCurrentContext(), &x, &y);
        if (x != lastX || y != lastY) {
            lastMove = std::chrono::steady_clock::now();
            fadeAlpha = 1.0f;
        }
        lastX = x; lastY = y;

        auto elapsed = std::chrono::steady_clock::now() - lastMove;
        if (std::chrono::duration<float>(elapsed).count() > 3.0f && fadeAlpha > 0.0f) {
            fadeAlpha -= 0.5f * 1.0f / 60.0f;
            if (fadeAlpha < 0.0f) fadeAlpha = 0.0f;
        }
    }

    void applyAlwaysOnTop(GLFWwindow* window) {
#ifdef _WIN32
        HWND hwnd = glfwGetWin32Window(window);
        LONG exStyle = GetWindowLong(hwnd, GWL_EXSTYLE);
        exStyle |= WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT;

        exStyle &= ~WS_EX_APPWINDOW;
        SetWindowLong(hwnd, GWL_EXSTYLE, exStyle);

        // Set layered window attributes (255 = fully opaque, but WS_EX_TRANSPARENT will handle input)
        SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);

        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
#elif defined(__linux__)
        Display* display = glfwGetX11Display();
        Window x11window = glfwGetX11Window(window);
        Atom stateAbove = XInternAtom(display, "_NET_WM_STATE_ABOVE", False);
        Atom wmState = XInternAtom(display, "_NET_WM_STATE", False);
        XChangeProperty(display, x11window, wmState, XA_ATOM, 32,
            PropModeAppend, (unsigned char*)&stateAbove, 1);
#elif defined(__APPLE__)
        id cocoaWindow = glfwGetCocoaWindow(window);
        objc_msgSend(cocoaWindow, sel_getUid("setLevel:"), 5);
#endif
    }

    void Run() {
        if (!glfwInit()) return;

        // Get the native resolution of the monitor
        GLFWmonitor* monitor = glfwGetPrimaryMonitor();
        const GLFWvidmode* mode = glfwGetVideoMode(monitor);
        const int fullScreenW = mode->width - 1;  // 3840
        const int fullScreenH = mode->height - 1; // 2160
        std::cout << "Monitor native resolution: " << fullScreenW << "x" << fullScreenH << std::endl;

        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
        glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
        glfwWindowHint(GLFW_SRGB_CAPABLE, GLFW_TRUE);

        // Create window at native resolution
        GLFWwindow* window = glfwCreateWindow(fullScreenW, fullScreenH, "Overlay", nullptr, nullptr);
        if (!window) return;

        // Ensure the window is positioned at (0, 0)
        glfwSetWindowPos(window, 0, 0);

        // Get actual window size (should match native resolution)
        int actualWindowW, actualWindowH;
        glfwGetWindowSize(window, &actualWindowW, &actualWindowH);
        std::cout << "Actual window size: " << actualWindowW << "x" << actualWindowH << std::endl;

        // Get DPI scaling factor
        float dpiScaleX, dpiScaleY;
        glfwGetWindowContentScale(window, &dpiScaleX, &dpiScaleY);
        std::cout << "DPI scaling factor: " << dpiScaleX << "x" << dpiScaleY << std::endl;

        applyAlwaysOnTop(window);
        glfwSetMouseButtonCallback(window, DragTracker::handleDrag);
        glfwMakeContextCurrent(window);
        if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) return;

        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glEnable(GL_FRAMEBUFFER_SRGB);

        glViewport(0, 0, actualWindowW, actualWindowH);
        GLint viewport[4];
        glGetIntegerv(GL_VIEWPORT, viewport);
        std::cout << "Viewport: " << viewport[2] << "x" << viewport[3] << std::endl;

        GLuint shaderProgram = setupShaderProgram();
        GLuint baseTexture = loadTexture("overlay.png");
        GLuint dimmerTexture = loadTexture(nullptr, true, actualWindowW, actualWindowH, 0, 0, 0, 255);

        GLuint fullVAO, fullVBO, fullEBO;
        setupQuad(fullVAO, fullVBO, fullEBO);

        GLuint bubbleVAO, bubbleVBO, bubbleEBO;
        setupBubbleQuad(bubbleVAO, bubbleVBO, bubbleEBO, actualWindowW, actualWindowH);

        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        brightnessOverlayAlpha = 0.5f;
        std::cout << "Initial brightnessOverlayAlpha: " << brightnessOverlayAlpha << std::endl;

        // Force an initial redraw and update
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);  // fully transparent
        glClear(GL_COLOR_BUFFER_BIT);
        //brightnessOverlayAlpha = 0.5f;
        //fadeAlpha = 1.0f;
        drawOverlay(shaderProgram, baseTexture, dimmerTexture, fullVAO, bubbleVAO);
        glfwSwapBuffers(window);

        int frameCount = 0;
        double lastTime = glfwGetTime();

        while (!glfwWindowShouldClose(window)) {
            glClear(GL_COLOR_BUFFER_BIT);

            glGetIntegerv(GL_VIEWPORT, viewport);
            std::cout << "Viewport before rendering: " << viewport[2] << "x" << viewport[3] << std::endl;

#ifdef _WIN32
            HWND hwnd = glfwGetWin32Window(window);
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);

            // Scale mouse coordinates from logical to native pixels
            //pt.x = static_cast<LONG>(pt.x * dpiScaleX);
            //pt.y = static_cast<LONG>(pt.y * dpiScaleY);
            const int bubbleLeft = actualWindowW - windowW - 10;
            const int bubbleTop = actualWindowH - windowH - 80;
            bool insideBubble = pt.x >= bubbleLeft && pt.x <= bubbleLeft + windowW &&
                pt.y >= bubbleTop && pt.y <= bubbleTop + windowH;
            std::cout << "Mouse position: (" << pt.x << ", " << pt.y << "), bubble area: ["
                << bubbleLeft << ", " << bubbleTop << "] to [" << bubbleLeft + windowW << ", "
                << bubbleTop + windowH << "], insideBubble: " << insideBubble << std::endl;

            LONG exStyle = GetWindowLong(hwnd, GWL_EXSTYLE);
            if (insideBubble) {
                exStyle &= ~WS_EX_TRANSPARENT;
            }
            else {
                exStyle |= WS_EX_TRANSPARENT;
            }
            SetWindowLong(hwnd, GWL_EXSTYLE, exStyle);
            SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
            LONG updatedExStyle = GetWindowLong(hwnd, GWL_EXSTYLE);
            std::cout << "insideBubble: " << insideBubble << ", exStyle: 0x" << std::hex << updatedExStyle << std::dec << std::endl;
#endif

            updateAlpha();
            DragTracker::updateDrag(window);
            drawOverlay(shaderProgram, baseTexture, dimmerTexture, fullVAO, bubbleVAO);

            //glFinish();
            glfwSwapBuffers(window);

            // Use glfwWaitEventsTimeout to ensure the loop proceeds at 60 FPS
            glfwWaitEventsTimeout(1.0 / 60.0);

            const int buttonW = 80;
            const int buttonH = 30;
            const int buttonX = bubbleLeft + (windowW - buttonW - 10);
            const int buttonY = bubbleTop + (windowH - buttonH - 10);

            if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS) {
                double mx, my;
                glfwGetCursorPos(window, &mx, &my);
                // Scale GLFW mouse coordinates to native pixels
                mx *= dpiScaleX;
                my *= dpiScaleY;
                if (mx >= buttonX && mx <= buttonX + buttonW &&
                    my >= buttonY && my <= buttonY + buttonH) {
                    ToggleOverlayBrightness();
                    std::this_thread::sleep_for(std::chrono::milliseconds(250));
                }
            }

            // Debug frame rate to confirm continuous rendering
            frameCount++;
            double currentTime = glfwGetTime();
            if (currentTime - lastTime >= 1.0) {
                std::cout << "Frames per second: " << frameCount << std::endl;
                frameCount = 0;
                lastTime = currentTime;
            }
        }

        glDeleteBuffers(1, &fullVBO);
        glDeleteBuffers(1, &fullEBO);
        glDeleteVertexArrays(1, &fullVAO);

        glDeleteBuffers(1, &bubbleVBO);
        glDeleteBuffers(1, &bubbleEBO);
        glDeleteVertexArrays(1, &bubbleVAO);

        glDeleteTextures(1, &baseTexture);
        glDeleteTextures(1, &dimmerTexture);
        glDeleteProgram(shaderProgram);
        glfwDestroyWindow(window);
        glfwTerminate();
    }

};

// namespace Overlay
int main() {
    Overlay app;
    app.ToggleOverlayBrightness();
    app.Run();
}