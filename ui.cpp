#include "ui.h"
#include "map.h"

#include <algorithm>
#include <iostream>
#include <string>

namespace {
// 这里只保存界面的开关和选中项。调试时暂时揭开迷雾，关闭后恢复。
constexpr int lightRadius = 5;
struct View {
    bool fog = false;
    bool debug = false;
    std::size_t selected = 0;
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

// 只显示 A 和 C 已写入的感知、记忆与剩余路径。没有数据时明确留空。
void printDebug(const GameState& game) {
    const Enemy* enemy = selectedEnemy(game);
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

void renderConsole(const GameState& game) {
    const Player& player = game.player;
    const int fill = filledWidth(player.hp, player.maxHp, 20);
    std::cout << "\nHP: " << player.hp << '/' << player.maxHp
              << " [" << std::string(fill, '=') << std::string(20 - fill, '-') << ']'
              << " | Crystals: " << player.crystals << '/' << REQUIRED_CRYSTALS
              << " | Turn: " << game.turn << '\n'
              << (player.crystals >= REQUIRED_CRYSTALS ? "Reach the exit (E)." : "Collect crystals (*).");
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
    if (view.debug) printDebug(game);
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
} // namespace

void initUI() {
    view = {};
    std::cout << "DungeonCrystal | Collect " << REQUIRED_CRYSTALS << " crystals and reach E\n"
              << "WASD move | F attack | Space wait | Q quit\n"
              << "V fog | F1 AI (full map) | T next enemy\n"
              << "Type a command, then Enter. Invalid input costs no turn.\n"
              << "# wall  . floor  E exit  P player  * crystal\n"
              << "H hunter  G guardian  A ambusher  R fleeing\n"
              << "+ heal  S speed  I invisibility\n";
}

void renderGame(const GameState& game) {
    renderConsole(game);
}

Command readCommand() {
    std::cout << "Command> " << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) return Command::Quit;
    // 保留单独的空格作为等待，兼容重定向的 CRLF。
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line == "F1" || line == "f1") return keyCommand('1');
    return line.size() == 1 ? keyCommand(line.front()) : Command::None;
}

void showGameResult(GameResult result) {
    switch (result) {
    case GameResult::Running: std::cout << "Game is running.\n"; break;
    case GameResult::Won: std::cout << "You won!\n"; break;
    case GameResult::Lost: std::cout << "You lost.\n"; break;
    case GameResult::Quit: std::cout << "Game ended: Quit.\n"; break;
    }
}

void closeUI() {
    std::cout << "Goodbye.\n";
}
