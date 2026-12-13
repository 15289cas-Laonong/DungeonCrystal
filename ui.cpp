#include "ui.h"
#include "map.h"

#include <algorithm>
#include <iostream>
#include <string>

namespace {
// 血条只做显示上的截断，不会把修正值写回玩家。
int filledWidth(int hp, int maxHp, int width) {
    if (maxHp <= 0) return 0;
    return static_cast<int>(static_cast<long long>(std::clamp(hp, 0, maxHp)) * width / maxHp);
}

char tileSymbol(const GameState& game, Point pos) {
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
    default: return Command::None;
    }
}
} // namespace

void initUI() {
    std::cout << "DungeonCrystal | Collect " << REQUIRED_CRYSTALS << " crystals and reach E\n"
              << "WASD move | F attack | Space wait | Q quit\n"
              << "Enter one key per line. Blank or invalid lines skip no turns.\n"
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
