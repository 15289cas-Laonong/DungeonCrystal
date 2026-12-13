#include "ui.h"
#include "map.h"

#include <algorithm>
#include <iostream>
#include <optional>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace {
// 这里只保存界面的开关和选中项。调试时暂时揭开迷雾，关闭后恢复。
constexpr int lightRadius = 5;
struct View {
    bool fog = false;
    bool debug = false;
    std::size_t selected = 0;
    std::optional<int> watchedId;
    EnemyState lastState = EnemyState::Patrol;
    std::string transition;
};
View view;

const Enemy* selectedEnemy(const GameState& game) {
    if (!view.debug) return nullptr;
    std::size_t count = 0;
    for (const auto& enemy : game.enemies)
        if (enemy.hp > 0) ++count;
    if (count == 0) return nullptr;
    std::size_t index = view.selected % count;
    for (const auto& enemy : game.enemies) {
        if (enemy.hp <= 0) continue;
        if (index == 0) return &enemy;
        --index;
    }
    return nullptr;
}

const char* stateName(EnemyState state) {
    switch (state) {
    case EnemyState::Patrol: return "Patrol";
    case EnemyState::Chase: return "Chase";
    case EnemyState::Search: return "Search";
    case EnemyState::Attack: return "Attack";
    case EnemyState::Flee: return "Flee";
    case EnemyState::Heal: return "Heal";
    }
    return "?";
}

std::string position(Point pos) {
    return "(" + std::to_string(pos.x) + "," + std::to_string(pos.y) + ")";
}

// 只比较连续观察到的同一敌人。切换对象时清空记录，避免误报状态变化。
void observeState(const Enemy* enemy, int turn) {
    if (!enemy || view.watchedId != enemy->id) {
        view.transition.clear();
        view.watchedId.reset();
    } else if (view.lastState != enemy->state) {
        view.transition = "T" + std::to_string(turn) + "  " + stateName(view.lastState)
                        + " -> " + stateName(enemy->state);
    }
    if (enemy) {
        view.watchedId = enemy->id;
        view.lastState = enemy->state;
    }
}

// 只显示 A 和 C 已写入的感知、记忆与剩余路径。没有数据时明确留空。
void printDebug(const Enemy* enemy) {
    if (!enemy) {
        std::cout << "AI | No living enemies.\n";
        return;
    }
    const auto& sight = enemy->perception;
    const auto& memory = enemy->memory;
    std::cout << "AI #" << enemy->id << ' ' << stateName(enemy->state)
              << " at " << position(enemy->pos) << " HP " << enemy->hp << '/' << enemy->maxHp
              << " | Range " << enemy->viewRange << " | Goal " << position(enemy->goal)
              << "\nSeen: " << (sight.seesPlayer ? position(sight.playerPos) : "-")
              << " | Memory: ";
    if (memory.hasLastSeen)
        std::cout << position(memory.lastSeen) << " @ turn " << memory.lastSeenTurn;
    else std::cout << '-';
    std::cout << " | Path:";
    if (enemy->path.empty()) std::cout << " -";
    for (Point step : enemy->path) std::cout << ' ' << position(step);
    std::cout << '\n';
    if (!view.transition.empty()) std::cout << "Change: " << view.transition << '\n';
}

// 血条只做显示上的截断，不会把修正值写回玩家。
int filledWidth(int hp, int maxHp, int width) {
    if (maxHp <= 0) return 0;
    return static_cast<int>(static_cast<long long>(std::clamp(hp, 0, maxHp)) * width / maxHp);
}

char tileSymbol(const GameState& game, Point pos) {
    // 玩家照明按曼哈顿距离裁剪，独立于 B 的敌人视线判断。
    if (view.fog && !view.debug && getDistance(game.player.pos, pos) > lightRadius)
        return ' ';
    if (game.player.pos == pos) return 'P';
    for (const auto& enemy : game.enemies) {
        if (enemy.hp <= 0 || enemy.pos != pos) continue;
        switch (enemy.type) {
        case EnemyType::Hunter: return 'H';
        case EnemyType::Guardian: return 'G';
        case EnemyType::Ambusher: return 'A';
        case EnemyType::Fleeing: return 'R';
        }
    }
    for (const auto& item : game.items) {
        if (item.collected || item.pos != pos) continue;
        switch (item.type) {
        case ItemType::Crystal: return '*';
        case ItemType::Heal: return '+';
        case ItemType::Speed: return 'S';
        case ItemType::Invisibility: return 'I';
        }
    }
    switch (game.map.tiles[pos.y][pos.x]) {
    case Tile::Wall: return '#';
    case Tile::Floor: return '.';
    case Tile::Exit: return 'E';
    }
    return '?';
}

void renderConsole(const GameState& game, const Enemy* focus) {
    const Player& player = game.player;
    const int fill = filledWidth(player.hp, player.maxHp, 20);
    std::cout << "\nHP: " << player.hp << '/' << player.maxHp
              << " [" << std::string(fill, '=') << std::string(20 - fill, '-') << ']'
              << " | Crystals: " << player.crystals << '/' << REQUIRED_CRYSTALS
              << " | Turn: " << game.turn << '\n';
    if (game.result == GameResult::Running)
        std::cout << (player.crystals >= REQUIRED_CRYSTALS ? "Reach the exit (E)." : "Collect crystals (*).");
    if (player.speedTurns > 0) std::cout << "  Speed: " << player.speedTurns;
    if (player.invisibleTurns > 0) std::cout << "  Invisible: " << player.invisibleTurns;
    if (view.debug) std::cout << "  [AI / full map]";
    else if (view.fog) std::cout << "  [Fog: " << lightRadius << "]";
    std::cout << '\n';
    // 先校验形状；不因损坏或非矩形数据访问越界。
    if (!isInside(game.map, {0, 0})) {
        std::cout << "[invalid map]\n";
        return;
    }
    for (int y = 0; y < game.map.height; ++y) {
        for (int x = 0; x < game.map.width; ++x)
            std::cout << tileSymbol(game, {x, y});
        std::cout << '\n';
    }
    const std::size_t begin = game.logs.size() > 3 ? game.logs.size() - 3 : 0;
    for (std::size_t i = begin; i < game.logs.size(); ++i)
        std::cout << "> " << game.logs[i] << '\n';
    if (view.debug) printDebug(focus);
}

Command keyCommand(int key) {
    switch (key) {
    case 'w': case 'W': return Command::Up;
    case 's': case 'S': return Command::Down;
    case 'a': case 'A': return Command::Left;
    case 'd': case 'D': return Command::Right;
    case 'f': case 'F': return Command::Attack;
    case ' ': return Command::Wait;
    case 'q': case 'Q': return Command::Quit;
    // 界面操作返回 None，不引入新指令，也不让 C 推进回合。
    case 'v': case 'V':
        if (!view.debug) view.fog = !view.fog;
        return Command::None;
    case '1':
        view.debug = !view.debug;
        view.selected = 0;
        return Command::None;
    case 't': case 'T':
        if (view.debug) ++view.selected;
        return Command::None;
    default: return Command::None;
    }
}

#ifdef _WIN32
// Windows 只使用系统自带的 GDI。固定大小的画布随窗口等比缩放。
constexpr int canvasW = 1060, canvasH = 696;
constexpr int boardX = 24, boardY = 80, boardW = 720, boardH = 480;
constexpr COLORREF ink = RGB(12, 17, 29), panel = RGB(24, 33, 51);
constexpr COLORREF divider = RGB(51, 68, 91), white = RGB(236, 243, 251);
constexpr COLORREF muted = RGB(158, 178, 205), aqua = RGB(72, 230, 210);
constexpr COLORREF gold = RGB(255, 198, 91), red = RGB(251, 110, 116);
constexpr COLORREF violet = RGB(191, 153, 255);

struct Window {
    HWND handle = nullptr;
    HDC buffer = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ original = nullptr;
    bool menu = true;
    bool closing = false;
};
Window win;
auto* const consoleInput = std::cin.rdbuf();
auto* const consoleOutput = std::cout.rdbuf();

void box(int x, int y, int w, int h, COLORREF color) {
    if (w <= 0 || h <= 0) return;
    RECT r{x, y, x + w, y + h};
    SetDCBrushColor(win.buffer, color);
    FillRect(win.buffer, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void outline(int x, int y, int w, int h, COLORREF color) {
    RECT r{x, y, x + w, y + h};
    SetDCBrushColor(win.buffer, color);
    FrameRect(win.buffer, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

std::wstring wide(const std::string& text) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring result(n, L' ');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, result.data(), n);
    result.pop_back();
    return result;
}

void label(int x, int y, int width, const std::wstring& text, COLORREF color,
           int size = 16, bool center = false) {
    HFONT font = CreateFontW(-size, 0, 0, 0, size >= 19 ? FW_BOLD : FW_NORMAL,
                            FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                            ANTIALIASED_QUALITY, 0, L"Microsoft YaHei UI");
    HGDIOBJ old = SelectObject(win.buffer, font);
    SetTextColor(win.buffer, color);
    RECT r{x, y, x + width, y + size + 10};
    DrawTextW(win.buffer, text.c_str(), -1, &r, DT_SINGLELINE | DT_NOPREFIX |
              DT_END_ELLIPSIS | (center ? DT_CENTER : DT_LEFT));
    SelectObject(win.buffer, old);
    DeleteObject(font);
}

// 用 12 × 12 的小网格绘制角色和道具，不需要外部图片。
void icon(char symbol, int x, int y, int size) {
    auto pixel = [=](int a, int b, int w, int h, COLORREF color) {
        const int left = a * size / 12, top = b * size / 12;
        box(x + left, y + top, (a + w) * size / 12 - left, (b + h) * size / 12 - top, color);
    };
    if (symbol == '*') {
        pixel(2, 5, 8, 3, RGB(28, 145, 164));
        pixel(3, 3, 6, 6, aqua);
        pixel(4, 2, 4, 8, aqua);
        pixel(5, 1, 2, 10, aqua);
        pixel(6, 4, 3, 5, RGB(43, 185, 196));
        pixel(6, 8, 2, 2, RGB(31, 139, 174));
        pixel(4, 3, 2, 3, white);
        pixel(3, 5, 1, 2, white);
    } else if (symbol == 'P') {
        pixel(2, 9, 8, 2, ink);
        pixel(4, 1, 4, 2, gold);
        pixel(3, 2, 6, 7, gold);
        pixel(2, 4, 8, 4, gold);
        pixel(3, 4, 6, 3, ink);
        pixel(4, 5, 1, 1, white);
        pixel(7, 5, 1, 1, white);
        pixel(2, 8, 8, 2, RGB(229, 128, 53));
        pixel(5, 8, 2, 2, white);
        pixel(4, 2, 2, 1, white);
    } else if (symbol == 'E') {
        pixel(1, 3, 10, 8, violet);
        pixel(3, 1, 6, 3, violet);
        pixel(3, 4, 6, 7, ink);
        pixel(4, 3, 4, 7, ink);
        pixel(4, 6, 4, 1, aqua);
        pixel(6, 5, 1, 3, aqua);
        pixel(4, 10, 4, 1, aqua);
    } else if (symbol == '+' || symbol == 'S' || symbol == 'I') {
        pixel(4, 1, 4, 2, gold);
        pixel(5, 3, 2, 2, white);
        pixel(2, 5, 8, 6, symbol == '+' ? red : symbol == 'S' ? gold : violet);
        label(x, y + size / 4, size, std::wstring(1, static_cast<wchar_t>(symbol)), ink, 13, true);
    } else if (symbol == 'H' || symbol == 'G' || symbol == 'A' || symbol == 'R') {
        const COLORREF color = symbol == 'H' ? red : symbol == 'G' ? violet :
                               symbol == 'A' ? RGB(236, 141, 69) : RGB(146, 216, 109);
        pixel(2, 1, 2, 4, color);
        pixel(8, 1, 2, 4, color);
        pixel(1, 4, 10, 6, color);
        pixel(3, 3, 6, 8, color);
        label(x, y + size / 6, size, std::wstring(1, static_cast<wchar_t>(symbol)), ink, 14, true);
    }
}

void drawBoard(const GameState& game, const Enemy* focus) {
    const Map& map = game.map;
    box(boardX, boardY, boardW, boardH, panel);
    if (!isInside(map, {0, 0})) {
        label(boardX, 300, boardW, L"地图数据无效", red, 20, true);
        return;
    }
    const int tile = std::min(boardW / map.width, boardH / map.height);
    if (tile < 1) {
        label(boardX, 300, boardW, L"地图尺寸超出画布", red, 20, true);
        return;
    }
    const int left = boardX + (boardW - map.width * tile) / 2;
    const int top = boardY + (boardH - map.height * tile) / 2;
    for (int y = 0; y < map.height; ++y) {
        for (int x = 0; x < map.width; ++x) {
            const Point pos{x, y};
            const int px = left + x * tile, py = top + y * tile;
            const char symbol = tileSymbol(game, pos);
            if (symbol == ' ') {
                box(px, py, tile, tile, ink);
                continue;
            }
            const bool wall = map.tiles[y][x] == Tile::Wall;
            COLORREF floor = (x + y) % 2 ? RGB(28, 39, 57) : RGB(31, 43, 62);
            // 范围线不代表能看穿墙壁；感知结果只读 perception。
            const int distance = focus ? getDistance(focus->pos, pos) : -1;
            if (focus && distance <= focus->viewRange) floor = RGB(66, 42, 57);
            if (symbol == 'P') floor = RGB(98, 75, 52);
            if (symbol == '*') floor = RGB(24, 77, 82);
            box(px, py, tile, tile, wall ? ink : floor);
            if (wall && tile >= 8) {
                box(px + 1, py, tile - 2, tile - 3, RGB(64, 82, 111));
                box(px + 1, py, tile - 2, 3, RGB(94, 117, 143));
                box(px + 3, py + 4, tile / 3, 2, RGB(77, 99, 126));
            }
            if (focus && distance == focus->viewRange) outline(px, py, tile, tile, red);
            if (tile >= 16) icon(symbol, px, py, tile);
            else if (symbol != '.' && symbol != '#') box(px, py, tile, tile, symbol == 'P' ? gold : aqua);
            if (!focus) continue;
            if (pos == focus->pos) outline(px, py, tile, tile, white);
            if (pos == focus->goal) outline(px + 1, py + 1, tile - 2, tile - 2, gold);
            if (focus->memory.hasLastSeen && pos == focus->memory.lastSeen)
                outline(px + 3, py + 3, tile - 6, tile - 6, violet);
        }
    }
    if (focus) {
        for (Point step : focus->path) {
            if (!isInside(map, step)) continue;
            const int mark = std::max(1, tile / 4);
            box(left + step.x * tile + (tile - mark) / 2, top + step.y * tile + tile - mark,
                mark, mark, aqua);
        }
    }
}

void drawPanel(const GameState& game, const Enemy* focus) {
    const auto& p = game.player;
    const auto number = [](int n) { return std::to_wstring(n); };
    box(766, 80, 270, 480, panel);
    label(788, 99, 165, L"生命值", muted);
    label(936, 96, 94, number(p.hp) + L" / " + number(p.maxHp), white, 19);
    box(788, 132, 226, 10, divider);
    box(788, 132, filledWidth(p.hp, p.maxHp, 226), 10, red);
    label(788, 161, 92, L"晶石", muted);
    label(936, 158, 85, number(p.crystals) + L" / " + number(REQUIRED_CRYSTALS), aqua, 19);
    for (int i = 0; i < REQUIRED_CRYSTALS; ++i) {
        const int x = 788 + i * 78;
        box(x, 192, 70, 6, i < p.crystals ? aqua : divider);
    }
    const wchar_t* objective = p.crystals >= REQUIRED_CRYSTALS ?
        L"已集齐，前往紫色出口" : L"寻找散落的晶石";
    if (game.result == GameResult::Won) objective = L"已抵达出口，任务完成";
    if (game.result == GameResult::Lost) objective = L"生命值已耗尽";
    label(788, 216, 226, objective, gold, 18);
    label(788, 248, 226, L"加速 " + number(p.speedTurns) + L" 回合   隐身 " +
          number(p.invisibleTurns) + L" 回合", muted, 15);
    box(788, 284, 226, 1, divider);
    if (!view.debug) {
        label(788, 301, 226, L"地牢图鉴", white, 19);
        const char symbols[] = {'P', '*', 'H', 'G', 'A', 'R', '+', 'S', 'I', 'E'};
        const wchar_t* names[] = {L"玩家", L"晶石", L"猎手", L"守卫者", L"伏击者",
                                  L"逃兵", L"治疗", L"加速", L"隐身", L"出口"};
        for (int i = 0; i < 10; ++i) {
            const int x = 788 + 116 * (i % 2), y = 339 + 41 * (i / 2);
            icon(symbols[i], x, y, 26);
            label(x + 35, y + 2, 78, names[i], muted);
        }
    } else if (!focus) {
        label(788, 303, 226, L"没有存活的敌人", muted);
    } else {
        const auto& sight = focus->perception;
        const auto& memory = focus->memory;
        label(788, 301, 230, L"#" + number(focus->id) + L"   " + wide(stateName(focus->state)), white, 19);
        label(788, 338, 226, L"生命 " + number(focus->hp) + L" / " + number(focus->maxHp) +
              L"     范围 " + number(focus->viewRange), red);
        label(788, 371, 226, L"位置    " + wide(position(focus->pos)), muted);
        label(788, 404, 226, L"目标    " + wide(position(focus->goal)), gold);
        label(788, 437, 226, L"感知    " + (sight.seesPlayer ?
              wide(position(sight.playerPos)) : std::wstring(L"未发现玩家")), white);
        label(788, 470, 226, L"记忆    " + (memory.hasLastSeen ?
              wide(position(memory.lastSeen)) + L"  T" + number(memory.lastSeenTurn) : std::wstring(L"无")), violet);
        label(788, 503, 226, L"路径    " + std::to_wstring(focus->path.size()) + L" 步", aqua);
        label(788, 531, 226, wide(view.transition), muted, 14);
    }
}

void drawMenu(GameResult result) {
    const bool start = result == GameResult::Running;
    const bool won = result == GameResult::Won;
    box(144, 152, 480, 336, ink);
    outline(144, 152, 480, 336, divider);
    box(342, 152, 84, 4, aqua);
    icon('*', 352, 177, 64);
    label(144, 248, 480, start ? L"地牢夺晶" : won ? L"成功逃离" : L"探险失败", white, 38, true);
    const auto mission = L"集齐 " + std::to_wstring(REQUIRED_CRYSTALS) + L" 枚晶石，抵达紫色出口";
    label(144, 313, 480, start ? mission : won ? L"晶石已带出地牢" : L"生命值已耗尽", muted, 18, true);
    box(257, 365, 254, 48, aqua);
    label(257, 375, 254, start ? L"Enter   进入地牢" : L"Enter   结束游戏", ink, 19, true);
    label(144, 434, 480, L"Q   退出游戏", muted, 15, true);
}

void drawWindow(const GameState& game, const Enemy* focus) {
    box(0, 0, canvasW, canvasH, ink);
    icon('*', 24, 20, 37);
    label(73, 18, 160, L"地牢夺晶", white, 27);
    label(215, 30, 285, L"D U N G E O N    C R Y S T A L", muted, 14);
    label(574, 26, 185, L"回合   " + std::to_wstring(game.turn), white, 19);
    label(766, 26, 270, view.debug ? L"AI 调试    /    全图" :
          view.fog ? L"迷雾    /    照明 " + std::to_wstring(lightRadius) + L" 格" :
          std::wstring(L"探索    /    全图"), aqua, 19);
    drawBoard(game, focus);
    drawPanel(game, focus);
    box(24, 580, 720, 96, panel);
    label(41, 594, 95, L"行动日志", muted, 15);
    const auto begin = game.logs.size() > 3 ? game.logs.size() - 3 : 0;
    for (auto i = begin; i < game.logs.size(); ++i)
        label(131, 590 + static_cast<int>(i - begin) * 26, 597, wide(game.logs[i]),
              i + 1 == game.logs.size() ? white : muted, 15);
    label(770, 584, 270, L"WASD  移动    F  攻击    空格  等待", white, 15);
    label(770, 617, 270, view.debug ? L"F1  关闭调试    T  切换敌人" : L"F1  调试    V  迷雾", aqua, 15);
    label(770, 650, 270, L"Esc  菜单    Q  退出", muted, 15);
    if (win.menu || game.result == GameResult::Won || game.result == GameResult::Lost)
        drawMenu(game.result);
    InvalidateRect(win.handle, nullptr, FALSE);
    UpdateWindow(win.handle);
}

// 重绘只复制最近一帧，不保存传入的 GameState 引用。
void paint(HWND window, HDC target) {
    RECT area{};
    GetClientRect(window, &area);
    const int w = area.right, h = area.bottom;
    const int width = std::min(w, h * canvasW / canvasH);
    const int height = width * canvasH / canvasW;
    if (width < 1 || height < 1 || !win.buffer) return;
    FillRect(target, &area, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    StretchBlt(target, (w - width) / 2, (h - height) / 2, width, height,
               win.buffer, 0, 0, canvasW, canvasH, SRCCOPY);
}

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window, &ps);
        paint(window, dc);
        EndPaint(window, &ps);
        return 0;
    }
    if (message == WM_PRINTCLIENT) {
        paint(window, reinterpret_cast<HDC>(w));
        return 0;
    }
    if (message == WM_CLOSE) {
        win.closing = true;
        return 0;
    }
    return DefWindowProcW(window, message, w, l);
}

void destroyWindow() {
    if (win.handle) DestroyWindow(win.handle);
    if (win.original) SelectObject(win.buffer, win.original);
    if (win.bitmap) DeleteObject(win.bitmap);
    if (win.buffer) DeleteDC(win.buffer);
    win = {};
}

bool openWindow() {
    // 管道输入、字符串流测试和非 Windows 平台保留控制台。
    if (std::cin.rdbuf() != consoleInput || std::cout.rdbuf() != consoleOutput) return false;
    wchar_t mode[16]{};
    if (GetEnvironmentVariableW(L"DUNGEON_UI", mode, 16) >= 16) mode[0] = 0;
    DWORD input = 0, output = 0;
    if (std::wstring(mode) != L"window" && (std::wstring(mode) == L"console" ||
        !GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &input) ||
        !GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &output))) return false;

    WNDCLASSW wc{};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.lpszClassName = L"DungeonCrystalUI";
    wc.style = CS_HREDRAW | CS_VREDRAW;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    RECT work{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0)) return false;
    int width = std::min<int>(canvasW, work.right - work.left - 40);
    width = std::min<int>(width, (work.bottom - work.top - 80) * canvasW / canvasH);
    if (width <= 0) return false;
    RECT r{0, 0, width, width * canvasH / canvasW};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    win.handle = CreateWindowExW(0, wc.lpszClassName, L"地牢夺晶  |  DungeonCrystal",
                                 WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                 r.right - r.left, r.bottom - r.top, nullptr, nullptr,
                                 wc.hInstance, nullptr);
    if (!win.handle) return false;
    HDC dc = GetDC(win.handle);
    win.buffer = CreateCompatibleDC(dc);
    win.bitmap = CreateCompatibleBitmap(dc, canvasW, canvasH);
    ReleaseDC(win.handle, dc);
    if (!win.buffer || !win.bitmap || !(win.original = SelectObject(win.buffer, win.bitmap))) {
        destroyWindow();
        return false;
    }
    SetBkMode(win.buffer, TRANSPARENT);
    box(0, 0, canvasW, canvasH, ink);
    ShowWindow(win.handle, SW_SHOW);
    return true;
}

// 仍由 main.cpp 驱动回合。菜单、调试按键和窗口重绘都不消耗回合。
Command windowCommand(bool finished = false) {
    MSG msg{};
    while (!win.closing && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.hwnd == win.handle && msg.message == WM_KEYDOWN) {
            if (msg.lParam & (1L << 30)) continue; // 屏蔽按住按键产生的重复消息。
            const int key = static_cast<int>(msg.wParam);
            if (key == 'Q') return Command::Quit;
            if (finished) {
                if (key == VK_RETURN || key == VK_ESCAPE) return Command::Quit;
                continue;
            }
            if (key == VK_ESCAPE || (win.menu && key == VK_RETURN)) {
                win.menu = !win.menu;
                return Command::None;
            }
            if (!win.menu) return keyCommand(key == VK_F1 ? '1' : key);
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return Command::Quit;
}
#endif
} // namespace

void initUI() {
    view = {};
#ifdef _WIN32
    if (win.handle) destroyWindow();
    if (openWindow()) return;
#endif
    std::cout << "DungeonCrystal | Collect " << REQUIRED_CRYSTALS << " crystals and reach E\n"
              << "WASD move | F attack | Space wait | Q quit\n"
              << "V fog | F1 AI (full map) | T next enemy\n"
              << "Type a command, then Enter. Invalid input costs no turn.\n"
              << "# wall  . floor  E exit  P player  * crystal\n"
              << "H hunter  G guardian  A ambusher  R fleeing\n"
              << "+ heal  S speed  I invisibility\n";
}

void renderGame(const GameState& game) {
    const Enemy* focus = selectedEnemy(game);
    observeState(focus, game.turn);
#ifdef _WIN32
    if (win.handle) {
        drawWindow(game, focus);
        return;
    }
#endif
    renderConsole(game, focus);
}

Command readCommand() {
#ifdef _WIN32
    if (win.handle) return windowCommand();
#endif
    std::cout << "Command> " << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) return Command::Quit;
    // 保留单独的空格作为等待，兼容重定向的 CRLF。
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line == "F1" || line == "f1") return keyCommand('1');
    return line.size() == 1 ? keyCommand(line.front()) : Command::None;
}

void showGameResult(GameResult result) {
#ifdef _WIN32
    if (win.handle) {
        if (result == GameResult::Won || result == GameResult::Lost) windowCommand(true);
        return;
    }
#endif
    switch (result) {
    case GameResult::Running: std::cout << "Game is running.\n"; break;
    case GameResult::Won: std::cout << "You won!\n"; break;
    case GameResult::Lost: std::cout << "You lost.\n"; break;
    case GameResult::Quit: std::cout << "Game ended: Quit.\n"; break;
    }
}

void closeUI() {
#ifdef _WIN32
    if (win.handle) {
        destroyWindow();
        return;
    }
#endif
    std::cout << "Goodbye.\n";
}
