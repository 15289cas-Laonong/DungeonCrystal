#include "ui.h"
#include "game.h"

#include <iostream>
#include <sstream>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#define CHECK(...) do { if (!(__VA_ARGS__)) { \
    std::cerr << "FAIL line " << __LINE__ << ": " << #__VA_ARGS__ << '\n'; \
    return 1; } } while (false)

namespace {
// 临时替换标准流，析构时恢复：测试不需要真人输入，也不改公共接口。
struct Streams {
    std::istringstream input;
    std::ostringstream output;
    std::streambuf* oldInput;
    std::streambuf* oldOutput;
    explicit Streams(const std::string& text) : input(text),
        oldInput(std::cin.rdbuf(input.rdbuf())), oldOutput(std::cout.rdbuf(output.rdbuf())) {}
    ~Streams() {
        std::cin.rdbuf(oldInput);
        std::cout.rdbuf(oldOutput);
        std::cin.clear();
    }
};
}

#ifdef _WIN32
// 手动运行 test_ui --window 才会打开真实窗口，普通 CTest 仍可在无桌面环境执行。
int testWindow() {
    CHECK(SetEnvironmentVariableW(L"DUNGEON_UI", L"window"));
    initUI();
    HWND window = FindWindowW(L"DungeonCrystalUI", nullptr);
    CHECK(window && GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId());
    GameState game = createGame();
    renderGame(game);
    auto press = [window](int key) {
        return PostMessageW(window, WM_KEYDOWN, key, 1) != FALSE;
    };
    // 菜单不能让玩家移动。先排入 Enter，避免在菜单里等待真人操作。
    CHECK(press('W') && press(VK_RETURN) && readCommand() == Command::None);
    for (int key : {'V', '1', 'T', '1', 'V'}) {
        CHECK(press(key) && readCommand() == Command::None);
        renderGame(game);
    }
    CHECK(press(VK_F1) && readCommand() == Command::None);
    CHECK(press('D') && readCommand() == Command::Right);
    CHECK(press('F') && readCommand() == Command::Attack);
    CHECK(press(VK_SPACE) && readCommand() == Command::Wait);
    CHECK(press(VK_ESCAPE) && readCommand() == Command::None);
    CHECK(press(VK_RETURN) && readCommand() == Command::None);
    for (GameResult result : {GameResult::Won, GameResult::Lost}) {
        game.result = result;
        renderGame(game);
        CHECK(press(VK_RETURN));
        showGameResult(result);
    }
    CHECK(press('Q') && readCommand() == Command::Quit);
    CHECK(PostMessageW(window, WM_CLOSE, 0, 0) && readCommand() == Command::Quit);
    closeUI();
    CHECK(!IsWindow(window));
    std::cout << "PASS window menu, keyboard, results and close.\n";
    return 0;
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--window") return testWindow();
#else
int main() {
#endif
    {
        Streams streams("w\nW\ns\nS\na\nA\nd\nD\nf\nF\n \nq\nQ\n\n?\nww\n.\n  \nw\r\n");
        for (Command expected : {Command::Up, Command::Up, Command::Down, Command::Down,
                                  Command::Left, Command::Left, Command::Right, Command::Right,
                                  Command::Attack, Command::Attack, Command::Wait,
                                  Command::Quit, Command::Quit, Command::None,
                                  Command::None, Command::None, Command::None,
                                  Command::None, Command::Up}) CHECK(readCommand() == expected);
        CHECK(readCommand() == Command::Quit); // EOF 安全退出。
    }
    {
        Streams streams("d"); // 文件末尾没有换行仍处理最后一个指令。
        CHECK(readCommand() == Command::Right);
        CHECK(readCommand() == Command::Quit);
    }
    {
        Streams streams("");
        GameState game = createGame();
        const auto tilesBefore = game.map.tiles;
        const auto logsBefore = game.logs;
        const Point playerBefore = game.player.pos;
        initUI();
        renderGame(game);
        showGameResult(GameResult::Running);
        showGameResult(GameResult::Won);
        showGameResult(GameResult::Lost);
        showGameResult(GameResult::Quit);
        closeUI();
        const std::string text = streams.output.str();
        for (const std::string token : {"WASD", "Space wait", "HP: 100/100",
                                       "Crystals: 0/3", "Turn: 0", "won", "lost", "Quit", "Goodbye"})
            CHECK(text.find(token) != std::string::npos);
        // 分割出实际地图行检查实体，而非只在图例中找到字符就算显示通过。
        std::istringstream lines(text);
        std::string line;
        int rows = 0, player = 0, enemy = 0, crystal = 0, exit = 0;
        while (std::getline(lines, line)) {
            if (line.size() != 30 || line.front() != '#') continue;
            ++rows;
            for (char symbol : line) {
                player += symbol == 'P'; enemy += symbol == 'H';
                crystal += symbol == '*'; exit += symbol == 'E';
            }
        }
        CHECK(rows == 20 && player == 1 && enemy == 1 && crystal == 3 && exit == 1);
        CHECK(game.map.tiles == tilesBefore && game.player.pos == playerBefore);
        CHECK(game.logs == logsBefore && game.player.hp == 100 && game.turn == 0);
        CHECK(game.items.size() == 3 && !game.items.front().collected);
        CHECK(game.enemies.front().pos == Point{6, 3} && game.enemies.front().hp == 100);
        game.map.tiles[0].clear();
        renderGame(game);
        CHECK(streams.output.str().find("[invalid map]") != std::string::npos);
    }
    {
        // 不依赖某张初始地图，逐格检查四种敌人、四种道具和叠放关系。
        Streams streams("");
        GameState game;
        game.map = {7, 2, std::vector<std::vector<Tile>>(2, std::vector<Tile>(7, Tile::Floor))};
        game.map.tiles[0][5] = Tile::Wall;
        game.map.tiles[0][6] = Tile::Exit;
        game.player.pos = {0, 0};
        game.player.hp = 35;
        game.player.maxHp = 70;
        game.player.crystals = REQUIRED_CRYSTALS;
        game.player.speedTurns = 3;
        game.player.invisibleTurns = 2;
        for (EnemyType type : {EnemyType::Hunter, EnemyType::Guardian, EnemyType::Ambusher,
                               EnemyType::Fleeing, EnemyType::Guardian}) {
            Enemy enemy;
            enemy.type = type;
            enemy.pos = {static_cast<int>(game.enemies.size()) + 1, 0};
            game.enemies.push_back(enemy);
        }
        game.enemies.back().hp = 0;
        game.items = {{{0, 1}, ItemType::Crystal}, {{1, 1}, ItemType::Heal},
                      {{2, 1}, ItemType::Speed}, {{3, 1}, ItemType::Invisibility},
                      {{4, 1}, ItemType::Crystal, true}, {{0, 0}, ItemType::Speed},
                      {{2, 0}, ItemType::Heal}};
        game.logs = {"oldest", "second", "third", "latest"};
        renderGame(game);
        const std::string frame = streams.output.str();
        CHECK(frame.find("\nPHGAR#E\n*+SI...\n") != std::string::npos);
        CHECK(frame.find("HP: 35/70 [==========----------]") != std::string::npos);
        CHECK(frame.find("Reach the exit") != std::string::npos);
        CHECK(frame.find("Speed: 3") != std::string::npos);
        CHECK(frame.find("Invisible: 2") != std::string::npos);
        CHECK(frame.find("oldest") == std::string::npos);
        CHECK(frame.find("> second\n> third\n> latest\n") != std::string::npos);
        game.player.maxHp = 0;
        renderGame(game);
        CHECK(streams.output.str().find("[--------------------]") != std::string::npos);
        CHECK(game.player.hp == 35 && game.items[4].collected && game.logs.size() == 4);
    }
    {
        Streams streams("v\nF1\nt\nT\nf1\nV\n1\n");
        GameState game;
        game.map = {8, 1, {std::vector<Tile>(8, Tile::Floor)}};
        game.map.tiles[0][7] = Tile::Exit;
        game.items = {{{5, 0}, ItemType::Crystal}};
        Enemy hunter;
        hunter.id = 42;
        hunter.pos = {6, 0};
        hunter.state = EnemyState::Chase;
        hunter.goal = {4, 0};
        hunter.perception = {true, {2, 0}, 4};
        hunter.memory = {true, {3, 0}, 7};
        hunter.path = {{5, 0}, {4, 0}};
        Enemy dead;
        dead.hp = 0;
        Enemy guard;
        guard.id = 93;
        guard.pos = {2, 0};
        guard.type = EnemyType::Guardian;
        game.enemies = {hunter, dead, guard};
        game.turn = 8;
        initUI();
        auto frame = [&]() {
            streams.output.str("");
            renderGame(game);
            return streams.output.str();
        };
        CHECK(readCommand() == Command::None);
        CHECK(frame().find("\nP.G..*  \n") != std::string::npos);
        CHECK(readCommand() == Command::None);
        const auto debug = frame();
        CHECK(debug.find("\nP.G..*HE\n") != std::string::npos);
        CHECK(debug.find("AI #42 Chase") != std::string::npos);
        CHECK(debug.find("Goal (4,0)") != std::string::npos);
        CHECK(debug.find("Seen: (2,0) | Memory: (3,0) @ turn 7") != std::string::npos);
        CHECK(debug.find("Path: (5,0) (4,0)") != std::string::npos);
        game.enemies.front().state = EnemyState::Search;
        ++game.turn;
        CHECK(frame().find("Change: T9  Chase -> Search") != std::string::npos);
        CHECK(readCommand() == Command::None);
        const auto other = frame();
        CHECK(other.find("AI #93 Patrol") != std::string::npos);
        CHECK(other.find("Change:") == std::string::npos);
        CHECK(other.find("Seen: - | Memory: - | Path: -") != std::string::npos);
        CHECK(readCommand() == Command::None);
        CHECK(frame().find("AI #42 Search") != std::string::npos);
        CHECK(readCommand() == Command::None);
        CHECK(frame().find("\nP.G..*  \n") != std::string::npos);
        CHECK(readCommand() == Command::None);
        CHECK(frame().find("\nP.G..*HE\n") != std::string::npos);
        CHECK(game.turn == 9 && game.enemies.front().path == hunter.path && game.logs.empty());
        game.enemies.clear();
        CHECK(readCommand() == Command::None);
        CHECK(frame().find("No living enemies") != std::string::npos);
        initUI();
        CHECK(frame().find("No living enemies") == std::string::npos);
        closeUI();
    }
    std::cout << "PASS UI commands, entities, HUD, results, fog and AI display.\n";
}
