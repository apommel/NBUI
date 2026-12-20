/*
 * show2.elf - Enhanced splash screen / loading screen tool
 * 
 * Modes:
 *   1. Simple image display (centered logo, runs until killed)
 *   2. Logo + progress bar + text
 *   3. Daemon mode for runtime updates via FIFO
 *
 * Usage (defaults are the always-dark Neo palette):
 *   show2.elf --mode=simple --image=<path> [--bgcolor=0x181A21]
 *   show2.elf --mode=progress --image=<path> [--bgcolor=0x181A21] [--fontcolor=0xECEEF2] [--text="message"] [--progress=0]
 *   show2.elf --mode=daemon --image=<path> [--bgcolor=0x181A21] [--fontcolor=0xECEEF2] [--text="message"]
 * 
 * Daemon mode FIFO commands (/tmp/show2.fifo):
 *   TEXT:message
 *   PROGRESS:50
 *   BGCOLOR:0xRRGGBB
 *   QUIT
 */

#include <iostream>
#include <string>
#include <map>
#include <memory>
#include <cstring>
#include <cmath>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <pthread.h>
#include <signal.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_ttf.h>

#include "embedded_font_neo_bold.h"

constexpr const char* FIFO_PATH = "/tmp/show2.fifo";
constexpr int MAX_TEXT_LEN = 256;
constexpr int PROGRESS_BAR_WIDTH = 400;
constexpr int FPS = 60;

// Dark-mode Neo palette used by the always-dark boot/install screens.
constexpr uint32_t NEO_DARK_BG = 0x181A21;
constexpr uint32_t NEO_DARK_INK = 0xECEEF2;
constexpr uint32_t NEO_DARK_YELLOW = 0xF2D05A;

enum class DisplayMode {
    Simple,
    Progress,
    Daemon
};

struct Config {
    DisplayMode mode = DisplayMode::Simple;
    std::string image_path;
    uint32_t bg_color_rgb = NEO_DARK_BG;
    uint32_t font_color_rgb = NEO_DARK_INK;
    std::string text;
    int progress = 0;
    int text_y_pct = 80;      // Text Y position as percentage of screen height
    int progress_y_pct = 90;  // Progress bar Y position as percentage of screen height
    int timeout_seconds = 0;  // Auto-close timeout (0 = no timeout)
    int logo_height = 0;      // Scale logo to this height (0 = no scaling)
    int font_size = 24;       // Font size in pixels
};

class ShowApp {
private:
    SDL_Window* window = nullptr;
    SDL_Surface* screen = nullptr;
    SDL_Surface* logo = nullptr;
    SDL_Surface* scaled_logo = nullptr;
    TTF_Font* font = nullptr;
    Config config;
    uint32_t bg_color_sdl = 0;
    SDL_Color font_color;
    std::string current_text;
    int current_progress = 0;
    int current_text_y_pct = 80;
    int current_progress_y_pct = 90;
    bool indeterminate_forward = true;
    uint32_t indeterminate_leg_start = 0;
    uint32_t start_time = 0;  // SDL ticks when app started
    bool running = true;
    pthread_mutex_t mutex;
    pthread_t fifo_thread_handle;

public:
    ShowApp(const Config& cfg) : config(cfg) {
        pthread_mutex_init(&mutex, nullptr);
        current_text = config.text;
        current_progress = config.progress;
        current_text_y_pct = config.text_y_pct;
        current_progress_y_pct = config.progress_y_pct;
        font_color.r = (config.font_color_rgb >> 16) & 0xFF;
        font_color.g = (config.font_color_rgb >> 8) & 0xFF;
        font_color.b = config.font_color_rgb & 0xFF;
        font_color.a = 255;
    }

    ~ShowApp() {
        cleanup();
        pthread_mutex_destroy(&mutex);
    }

    bool initialize() {
        // Initialize SDL
        if (SDL_Init(SDL_INIT_VIDEO) < 0) {
            std::cerr << "SDL_Init failed: " << SDL_GetError() << std::endl;
            return false;
        }

        SDL_ShowCursor(0);

        window = SDL_CreateWindow("", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
                                   0, 0, SDL_WINDOW_SHOWN);
        if (!window) {
            std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << std::endl;
            SDL_Quit();
            return false;
        }

        screen = SDL_GetWindowSurface(window);
        if (!screen) {
            std::cerr << "SDL_GetWindowSurface failed: " << SDL_GetError() << std::endl;
            return false;
        }

        // Set background color
        bg_color_sdl = SDL_MapRGB(screen->format,
                                  (config.bg_color_rgb >> 16) & 0xFF,
                                  (config.bg_color_rgb >> 8) & 0xFF,
                                  config.bg_color_rgb & 0xFF);

        // Load image
        if (access(config.image_path.c_str(), F_OK) == 0) {
            logo = IMG_Load(config.image_path.c_str());
            if (!logo) {
                std::cerr << "IMG_Load failed: " << IMG_GetError() << std::endl;
            } else if (config.logo_height > 0 && logo->h != config.logo_height) {
                // Scale logo to specified height, maintaining aspect ratio
                float scale = (float)config.logo_height / logo->h;
                int new_width = (int)(logo->w * scale);
                int new_height = config.logo_height;
                
                // Create a new surface with the target dimensions
                scaled_logo = SDL_CreateRGBSurface(0, new_width, new_height, 
                                                   logo->format->BitsPerPixel,
                                                   logo->format->Rmask,
                                                   logo->format->Gmask,
                                                   logo->format->Bmask,
                                                   logo->format->Amask);
                if (scaled_logo) {
                    // Scale using software rendering
                    SDL_Rect dst_rect = {0, 0, new_width, new_height};
                    SDL_BlitScaled(logo, nullptr, scaled_logo, &dst_rect);
                    SDL_FreeSurface(logo);
                    logo = scaled_logo;
                    scaled_logo = nullptr;
                } else {
                    std::cerr << "Failed to create scaled surface" << std::endl;
                }
            }
        } else {
            std::cerr << "Image not found: " << config.image_path << std::endl;
        }

        // Initialize font
        if (TTF_Init() < 0) {
            std::cerr << "TTF_Init failed: " << TTF_GetError() << std::endl;
        } else {
            SDL_RWops* rw = SDL_RWFromConstMem(NeoBold_ttf, NeoBold_ttf_len);
            if (rw) {
                font = TTF_OpenFontRW(rw, 1, config.font_size);
                if (!font) {
                    std::cerr << "Failed to load embedded font: " << TTF_GetError() << std::endl;
                }
            } else {
                std::cerr << "Failed to create RWops for embedded font" << std::endl;
            }
        }

        return true;
    }

    void run() {
        start_time = SDL_GetTicks();
        
        switch (config.mode) {
            case DisplayMode::Simple:
            case DisplayMode::Progress:
                runSimpleLoop();
                break;

            case DisplayMode::Daemon:
                runDaemonMode();
                break;
        }
    }

    void stop() {
        running = false;
    }

    bool isRunning() const {
        return running;
    }

    static uint32_t parseColor(const std::string& color_str) {
        std::string hex = color_str;
        if (hex.find("0x") == 0 || hex.find("0X") == 0) {
            hex = hex.substr(2);
        } else if (hex[0] == '#') {
            hex = hex.substr(1);
        }
        return static_cast<uint32_t>(std::stoul(hex, nullptr, 16));
    }

private:
    void runSimpleLoop() {
        while (running) {
            render();
            
            // Check timeout if configured
            if (config.timeout_seconds > 0) {
                uint32_t elapsed_ms = SDL_GetTicks() - start_time;
                uint32_t timeout_ms = static_cast<uint32_t>(config.timeout_seconds) * 1000;
                if (elapsed_ms >= timeout_ms) {
                    running = false;
                    break;
                }
            }
            
            SDL_Delay(1000 / FPS);
        }
    }

    void runDaemonMode() {
        unlink(FIFO_PATH);
        if (mkfifo(FIFO_PATH, 0666) < 0) {
            perror("mkfifo");
        }

        pthread_create(&fifo_thread_handle, nullptr, fifoThreadEntry, this);

        while (running) {
            render();
            SDL_Delay(1000 / FPS);
        }

        pthread_join(fifo_thread_handle, nullptr);
        unlink(FIFO_PATH);
    }

    static void* fifoThreadEntry(void* arg) {
        static_cast<ShowApp*>(arg)->fifoThread();
        return nullptr;
    }

    void fifoThread() {
        while (running) {
            int fd = open(FIFO_PATH, O_RDONLY);
            if (fd < 0) {
                sleep(1);
                continue;
            }

            // Keep reading from this FIFO connection until writer closes
            char buffer[512];
            while (running) {
                ssize_t bytes = read(fd, buffer, sizeof(buffer) - 1);
                if (bytes <= 0) {
                    // Writer closed connection or error, reopen FIFO
                    break;
                }
                
                buffer[bytes] = '\0';

                // Process potentially multiple commands in buffer
                char* line = strtok(buffer, "\n");
                while (line != nullptr && running) {
                    std::string cmd(line);
                    
                    if (cmd.find("TEXT:") == 0) {
                        pthread_mutex_lock(&mutex);
                        current_text = cmd.substr(5);
                        pthread_mutex_unlock(&mutex);
                    } else if (cmd.find("PROGRESS:") == 0) {
                        pthread_mutex_lock(&mutex);
                        current_progress = std::stoi(cmd.substr(9));
                        pthread_mutex_unlock(&mutex);
                    } else if (cmd == "QUIT") {
                        running = false;
                    } else if (cmd.find("BGCOLOR:") == 0) {
                        pthread_mutex_lock(&mutex);
                        uint32_t rgb = parseColor(cmd.substr(8));
                        bg_color_sdl = SDL_MapRGB(screen->format,
                                                  (rgb >> 16) & 0xFF,
                                                  (rgb >> 8) & 0xFF,
                                                  rgb & 0xFF);
                        pthread_mutex_unlock(&mutex);
                    } else if (cmd.find("FONTCOLOR:") == 0) {
                        pthread_mutex_lock(&mutex);
                        uint32_t rgb = parseColor(cmd.substr(10));
                        font_color.r = (rgb >> 16) & 0xFF;
                        font_color.g = (rgb >> 8) & 0xFF;
                        font_color.b = rgb & 0xFF;
                        font_color.a = 255;
                        pthread_mutex_unlock(&mutex);
                    } else if (cmd.find("TEXTY:") == 0) {
                        pthread_mutex_lock(&mutex);
                        current_text_y_pct = std::stoi(cmd.substr(6));
                        pthread_mutex_unlock(&mutex);
                    } else if (cmd.find("PROGRESSY:") == 0) {
                        pthread_mutex_lock(&mutex);
                        current_progress_y_pct = std::stoi(cmd.substr(10));
                        pthread_mutex_unlock(&mutex);
                    }
                    
                    line = strtok(nullptr, "\n");
                }
            }

            close(fd);
        }
    }

    void render() {
        pthread_mutex_lock(&mutex);

        SDL_FillRect(screen, nullptr, bg_color_sdl);

        if (config.mode == DisplayMode::Simple) {
            renderSimple();
        } else {
            renderProgress();
        }

        SDL_UpdateWindowSurface(window);
        pthread_mutex_unlock(&mutex);
    }

    void renderSimple() {
        // Draw logo - always centered without stretching
        if (logo) {
            SDL_Rect src = {0, 0, logo->w, logo->h};
            SDL_Rect logo_dst = {
                (screen->w - logo->w) / 2,
                (screen->h - logo->h) / 2,
                logo->w,
                logo->h
            };
            SDL_BlitSurface(logo, &src, screen, &logo_dst);
        }

        // Draw text at percentage-based Y position
        if (font && !current_text.empty()) {
            SDL_Surface* text_surface = TTF_RenderUTF8_Blended(font, current_text.c_str(), font_color);
            if (text_surface) {
                int text_y = (screen->h * current_text_y_pct) / 100;
                int max_w = screen->w - 40;
                if (max_w < 1) max_w = 1;
                int dst_w = text_surface->w;
                int dst_h = text_surface->h;
                if (dst_w > max_w) {
                    dst_h = dst_h * max_w / dst_w;
                    dst_w = max_w;
                }
                SDL_Rect text_dst = {
                    (screen->w - dst_w) / 2,
                    text_y,
                    dst_w,
                    dst_h
                };
                if (dst_w == text_surface->w && dst_h == text_surface->h)
                    SDL_BlitSurface(text_surface, nullptr, screen, &text_dst);
                else
                    SDL_BlitScaled(text_surface, nullptr, screen, &text_dst);
                SDL_FreeSurface(text_surface);
            }
        }
    }

    void renderProgress() {
        renderSimple(); // Draw logo and text first

        // Draw progress bar at percentage-based Y position
        int progress_y = (screen->h * current_progress_y_pct) / 100;
        drawProgressBar(progress_y);
    }

    static int cornerInset(int row, int radius) {
        if (row >= radius) return 0;
        float dy = (float)(radius - row) - 0.5f;
        float dx = std::sqrt((float)(radius * radius) - dy * dy);
        int inset = radius - (int)(dx + 0.5f);
        return inset < 0 ? 0 : inset;
    }

    void fillRoundRect(int x, int y, int w, int h, int radius, uint32_t color) {
        if (w <= 0 || h <= 0) return;
        int max_radius = (w < h ? w : h) / 2;
        if (radius > max_radius) radius = max_radius;
        if (radius <= 0) {
            SDL_Rect r = {x, y, w, h};
            SDL_FillRect(screen, &r, color);
            return;
        }
        SDL_Rect middle = {x, y + radius, w, h - radius * 2};
        SDL_FillRect(screen, &middle, color);
        for (int i = 0; i < radius; i++) {
            int inset = cornerInset(i, radius);
            SDL_Rect top = {x + inset, y + i, w - inset * 2, 1};
            SDL_Rect bottom = {x + inset, y + h - 1 - i, w - inset * 2, 1};
            SDL_FillRect(screen, &top, color);
            SDL_FillRect(screen, &bottom, color);
        }
    }

    void drawProgressBar(int y) {
        int progress = current_progress;
        int ui_scale = (screen->w >= 1024 && screen->h >= 768) ? 3 : 2;
        int border = 3;
        int shadow = 2 * ui_scale;
        if (shadow < 5) shadow = 5;
        int radius = 4 * ui_scale;
        int bar_w = PROGRESS_BAR_WIDTH;
        int bar_h = 10 * ui_scale;
        int x = (screen->w - bar_w) / 2;
        if (y + bar_h + shadow > screen->h) y = screen->h - bar_h - shadow;

        uint32_t shadow_color = SDL_MapRGB(screen->format, 0x00, 0x00, 0x00);
        uint32_t border_color = SDL_MapRGB(screen->format, 0xEC, 0xEE, 0xF2);
        uint32_t track_color = SDL_MapRGB(screen->format, 0x18, 0x1A, 0x21);
        uint32_t fill_color = SDL_MapRGB(screen->format,
                                         (NEO_DARK_YELLOW >> 16) & 0xFF,
                                         (NEO_DARK_YELLOW >> 8) & 0xFF,
                                         NEO_DARK_YELLOW & 0xFF);

        // Match NEO_progress: rounded track card with ink border, offset hard
        // shadow, and an inset yellow fill.
        fillRoundRect(x + shadow, y + shadow, bar_w, bar_h, radius, shadow_color);
        fillRoundRect(x, y, bar_w, bar_h, radius, border_color);
        int inner_radius = radius - border;
        if (inner_radius < 0) inner_radius = 0;
        fillRoundRect(x + border, y + border, bar_w - border * 2, bar_h - border * 2,
                      inner_radius, track_color);

        int inset = border + 2 * ui_scale;
        int content_x = x + inset;
        int content_y = y + inset;
        int content_w = bar_w - inset * 2;
        int content_h = bar_h - inset * 2;
        if (content_w <= 0 || content_h <= 0) return;
        int content_radius = 2 * ui_scale;
        if (content_radius > content_h / 2) content_radius = content_h / 2;

        // Indeterminate progress animation (progress == -1)
        if (progress == -1) {
            // Ease-out sweeps: each pass starts fast and slows into the edge.
            const uint32_t sweep_ms = 425;
            const float segment_width = 0.3f;
            uint32_t now = SDL_GetTicks();
            if (indeterminate_leg_start == 0) indeterminate_leg_start = now;
            while (now - indeterminate_leg_start >= sweep_ms) {
                indeterminate_leg_start += sweep_ms;
                indeterminate_forward = !indeterminate_forward;
            }
            float t = (float)(now - indeterminate_leg_start) / (float)sweep_ms;
            float inv = 1.0f - t;
            float eased = 1.0f - inv * inv * inv; // ease-out cubic
            float pos = indeterminate_forward ? eased : 1.0f - eased;
            int segment_pixel_width = (int)(content_w * segment_width);
            if (segment_pixel_width < content_radius * 2)
                segment_pixel_width = content_radius * 2;
            if (segment_pixel_width > content_w)
                segment_pixel_width = content_w;
            int max_offset = content_w - segment_pixel_width;
            int segment_x = content_x + (int)(max_offset * pos);
            fillRoundRect(segment_x, content_y, segment_pixel_width, content_h,
                          content_radius, fill_color);
        }
        else {
            if (progress < 0) progress = 0;
            if (progress > 100) progress = 100;
            if (progress > 0) {
                int fill_width = content_w * progress / 100;
                fillRoundRect(content_x, content_y, fill_width, content_h,
                              content_radius, fill_color);
            }
        }
    }

    void cleanup() {
        if (scaled_logo) {
            SDL_FreeSurface(scaled_logo);
            scaled_logo = nullptr;
        }
        
        if (logo) {
            SDL_FreeSurface(logo);
            logo = nullptr;
        }

        if (font) {
            TTF_CloseFont(font);
            TTF_Quit();
            font = nullptr;
        }

        if (window) {
            SDL_DestroyWindow(window);
            window = nullptr;
        }

        SDL_Quit();
    }
};

// Global app pointer for signal handler
static ShowApp* g_app = nullptr;

void signalHandler(int signum) {
    if (signum == SIGINT && g_app) {
        g_app->stop();
    }
}

std::map<std::string, std::string> parseArguments(int argc, char* argv[]) {
    std::map<std::string, std::string> args;

    for (int i = 1; i < argc; i++) {
        std::string arg(argv[i]);
        
        if (arg.find("--") == 0) {
            size_t eq_pos = arg.find('=');
            if (eq_pos != std::string::npos) {
                std::string key = arg.substr(2, eq_pos - 2);
                std::string value = arg.substr(eq_pos + 1);
                args[key] = value;
            } else {
                args[arg.substr(2)] = "true";
            }
        }
    }

    return args;
}

void printUsage() {
    std::cout << "Usage:\n";
    std::cout << "  Simple mode:   show2.elf --mode=simple --image=<path> [--bgcolor=0x181A21] [--fontcolor=0xECEEF2]\n";
    std::cout << "                 [--text=\"message\"] [--texty=80] [--progressy=90]\n";
    std::cout << "                 [--logoheight=N] [--fontsize=24] [--timeout=N]\n";
    std::cout << "  Progress mode: show2.elf --mode=progress --image=<path> [--bgcolor=0x181A21] [--fontcolor=0xECEEF2]\n";
    std::cout << "                 [--text=\"message\"] [--progress=0] [--texty=80] [--progressy=90]\n";
    std::cout << "                 [--logoheight=N] [--fontsize=24] [--timeout=N]\n";
    std::cout << "  Daemon mode:   show2.elf --mode=daemon --image=<path> [--bgcolor=0x181A21] [--fontcolor=0xECEEF2]\n";
    std::cout << "                 [--text=\"message\"] [--texty=80] [--progressy=90] [--logoheight=N] [--fontsize=24]\n";
    std::cout << "\n";
    std::cout << "Position parameters (texty, progressy) are percentages of screen height (0-100)\n";
    std::cout << "Default positions: texty=80, progressy=90\n";
    std::cout << "Logo height parameter (logoheight) scales the logo to the specified height in pixels (0 = no scaling)\n";
    std::cout << "Font size parameter (fontsize) sets the text size in pixels (default = 24)\n";
    std::cout << "Timeout parameter (timeout) is in seconds (0 = no timeout, runs until killed)\n";
    std::cout << "\n";
    std::cout << "Daemon mode commands via FIFO (" << FIFO_PATH << "):\n";
    std::cout << "  echo \"TEXT:Your message\" > " << FIFO_PATH << "\n";
    std::cout << "  echo \"PROGRESS:50\" > " << FIFO_PATH << "\n";
    std::cout << "  echo \"BGCOLOR:0x123456\" > " << FIFO_PATH << "\n";
    std::cout << "  echo \"FONTCOLOR:0xFFFFFF\" > " << FIFO_PATH << "\n";
    std::cout << "  echo \"TEXTY:80\" > " << FIFO_PATH << "\n";
    std::cout << "  echo \"PROGRESSY:90\" > " << FIFO_PATH << "\n";
    std::cout << "  echo \"QUIT\" > " << FIFO_PATH << "\n";
}

int main(int argc, char* argv[]) {
    auto args = parseArguments(argc, argv);

    if (args.find("help") != args.end() || args.find("image") == args.end() || args.find("mode") == args.end()) {
        printUsage();
        return args.find("help") != args.end() ? 0 : 1;
    }

    Config config;
    config.image_path = args["image"];

    // Parse mode
    std::string mode_str = args["mode"];
    if (mode_str == "simple") {
        config.mode = DisplayMode::Simple;
    } else if (mode_str == "progress") {
        config.mode = DisplayMode::Progress;
    } else if (mode_str == "daemon") {
        config.mode = DisplayMode::Daemon;
    } else {
        std::cerr << "Unknown mode: " << mode_str << std::endl;
        printUsage();
        return 1;
    }

    // Parse optional arguments
    if (args.find("bgcolor") != args.end()) {
        config.bg_color_rgb = ShowApp::parseColor(args["bgcolor"]);
    }

    if (args.find("fontcolor") != args.end()) {
        config.font_color_rgb = ShowApp::parseColor(args["fontcolor"]);
    }

    if (args.find("text") != args.end()) {
        config.text = args["text"];
    }

    if (args.find("progress") != args.end()) {
        config.progress = std::stoi(args["progress"]);
    }

    if (args.find("texty") != args.end()) {
        config.text_y_pct = std::stoi(args["texty"]);
    }

    if (args.find("progressy") != args.end()) {
        config.progress_y_pct = std::stoi(args["progressy"]);
    }

    if (args.find("timeout") != args.end()) {
        config.timeout_seconds = std::stoi(args["timeout"]);
    }

    if (args.find("logoheight") != args.end()) {
        config.logo_height = std::stoi(args["logoheight"]);
    }

    if (args.find("fontsize") != args.end()) {
        config.font_size = std::stoi(args["fontsize"]);
    }

    // Create and run app
    ShowApp app(config);
    g_app = &app;

    signal(SIGINT, signalHandler);

    if (!app.initialize()) {
        return 1;
    }

    app.run();

    return 0;
}