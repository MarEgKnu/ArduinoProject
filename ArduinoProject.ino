#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include "Sprite.hpp"
#include "Shapes.hpp"
#include "SizedArray.hpp"
#include "EntityContainer.hpp"
#include <EEPROM.h>
#include <TimerOne.h>
#include "Sound.hpp"

enum class Difficulty : uint8_t {
  Easy = 0,
  Medium = 1,
  Hard = 2,
};

enum class Direction : uint8_t {
  None = 4,
  Left = 0,
  Right = 1,
  Up = 2,
  Down = 3
};

enum class BulletDirection : uint8_t {
  Left = 0,
  Right = 1,
  Up = 2,
  Down = 3
};

enum class BulletType : uint8_t {
  Normal,
  SlowHighDamage,
  FastLowDamage,
  NoBlock
};

enum class SceneType : uint8_t {
  MainMenu,
  DifficultyMenu,
  Leaderboard,
  Ingame,
  GameOver
};


struct ShieldState {
  Direction direction = Direction::None;
  Rectangle position = { 0, 0 };
};

struct Bullet {
  Vector16 lastDrawPosition = { -1, -1 };  // this value should be negative when it is just been spawned in, and thus does not have a last position
  Vector16 position = { 0, 0 };
  BulletDirection direction = BulletDirection::Down;
  BulletType type = BulletType::Normal;
  bool needsRedraw = true;
};

struct leaderboardEntry {
  Difficulty diff;
  uint32_t score;
};

const uint8_t bulletWeights[] = {
  50, // Normal
  15, // SlowHighDamage
  15, // FastLowDamage
  20 // NoBlock
};
const uint8_t bulletDamage[] = {
  2, // Normal
  4, // SlowHighDamage
  1, // FastLowDamage
  2 // NoBlock
};
const uint8_t bulletSpeed[] = {
  5, // Normal
  3, // SlowHighDamage
  7, // FastLowDamage
  5 // NoBlock
};

const uint8_t bulletWeightSize = sizeof(bulletWeights) / sizeof(bulletWeights[0]);

const uint8_t totalBulletWeights = [&]() {
  int totalWeight = 0;
  for(int i = 0; i < bulletWeightSize;i++) {
    totalWeight += bulletWeights[i];
  }
  return totalWeight;
}();


// Define the TFT pins
#define TFT_CS 10
#define TFT_DC 9
#define TFT_RST 8
#define vert A12
#define horz A11
#define SEL_PIN 22

const int screenSizeX = 320;
const int screenSizeY = 240;

const int playAreaX = 240;
const int playAreaY = 240;

const int playAreaStartX = 40;
const int playAreaEndX = 280;

const int playAreaStartY = 0;
const int playAreaEndY = 240;

const int heartSizeX = 8;
const int heartSizeY = 7;

const int bulletSizeX = 5;
const int bulletSizeY = 5;

// Midpoint of the player is in the middle of the screen
const int heartMidpointX = screenSizeX / 2;
const int heartMidpointY = screenSizeY / 2;

// Supposed to appear in the middle of the screen
const int heartDrawPosX = heartMidpointX - (heartSizeX * pixel_multiplier / 2);
const int heartDrawPosY = heartMidpointY - (heartSizeY * pixel_multiplier / 2);


// How far the shield should be from the player object.
const int shieldOffsetFromPlayer = 6;

const int shieldSizeX = 2;
const int shieldSizeY = 10;

// Position to start drawing the hp ingame
const Vector16 healthDrawPosition = {42, 0};

// The text to draw before the actual hp value
const char* healthText = "HP: ";
// How many pixels to the right of the health text should the value appear
const int16_t healthValueOffset = 0;

// Position to start drawing the score ingame
const Vector16 scoreDrawPosition = {42, 25};

// The text to draw before the actual score value
const char* scoreText = "Score: ";
// How many pixels to the right of the score text should the value appear
const int16_t scoreValueOffset = 0;

// how many microsec it will take on each difficulty for the base speed to double
const unsigned long easySpeedDoubleTime = 15L * 1000L * 1000L;
const unsigned long normalSpeedDoubleTime = 10L * 1000L * 1000L;
const unsigned long hardSpeedDoubleTime = 5L * 1000L * 1000L;

// EEPROM save slot offset
const int EEPROMOffset = 0;

// max slots available for display on the leaderboard
const int leaderboardSlots = 8;

unsigned long lastBulletUpdate = 0;
const int bulletUpdateInterval = 64;

unsigned long lastControlsUpdate = 0;
const int controlsUpdateInterval = 32;

// speed of bullet spawn, defined as number of bullet updates which must happen before one bullet is spawned. Set by difficulty
int bulletRate = 11;
// Counts up for each bullet update until it reached bulletRate, at which point it will be reset to zero again and a new bullet is spawned
unsigned long bulletUpdateCounter = 0;

// Num frames per second
const int frameRate = 30;
const int msPerFrame = 1000 / frameRate;
unsigned long lastFrame = 0;

const uint64_t correctSaveChecksum = 0xAF901D3B1C8C10B5; // The save data checksum must match this magic constant, if not it is considered corrupted/not valid

//Gamestate variables


// Current scene. This is basically which "Screen" we're on
SceneType currentScene = SceneType::MainMenu;

Difficulty currentDifficulty = Difficulty::Medium;

// self explanatory
bool healthHasChanged = true;

// The bounds where the health text ("HP: ") is drawn. Used to find the coords for where the health value is drawn
Rectangle healthTextBounds{};
// The bounds where the health value  is drawn. Used to un-draw it when it changes
Rectangle healthValueBounds{};

// Works the same way as the health above, but with score instead
Rectangle scoreTextBounds{};
Rectangle scoreValueBounds{};

// Will be changed by timer interrupt
volatile int32_t speedMultiplier = 1;

//container to keep track of active bullets.
EntityContainer<Bullet, 8> bullets = {};
// array of bullets to be deleted (removed from the screen). They are added to this array when they become inactive (hits something)
SizedArray<Bullet, 8> deletedBullets = {};

// Keeps track of the cycle of directions a bullet may spawn from, so that the spawn direction works in a "round-robin" way to ensure that it is not possible all bullets spawn in the same direction
SizedArray<BulletDirection, 4> bulletSpawnCycle = {};

// Leaderboard of high scores
SizedArray<leaderboardEntry, leaderboardSlots> leaderboard = {};

// how many hits the player can take. May be modified by difficulty
int health = 10;

uint32_t currentScore = 0;     // current score for player
bool scoreHasChanged = false;  // flag for when the score changes, and drawing a new counter is needed

// The current position (and bounding box) of the player shield, with a direction
ShieldState currentShieldState{};
// The last drawn shield state
ShieldState lastDrawnShieldState{};
// Should be set to true when the position of the shield changes, or it takes a hit
bool shieldNeedsRedraw = true;

// Should only be set to true when player receives a hit
bool playerNeedsRedraw = true;

Direction lastJoystickDirection = Direction::None;


// Initialize the display
Adafruit_ILI9341 tft(TFT_CS, TFT_DC, 11, 13, TFT_RST, 12);


const Sprite<heartSizeX, heartSizeY> heart = {
  .data = {
    { 0, 1, 1, 0, 0, 1, 1, 0 },
    { 1, 1, 1, 1, 1, 1, 1, 1 },
    { 1, 1, 1, 1, 1, 1, 1, 1 },
    { 1, 1, 1, 1, 1, 1, 1, 1 },
    { 0, 1, 1, 1, 1, 1, 1, 0 },
    { 0, 0, 1, 1, 1, 1, 0, 0 },
    { 0, 0, 0, 1, 1, 0, 0, 0 },
  }
};

const Sprite<bulletSizeX, bulletSizeY> bulletNormal = {
  .data = {
    { 0, 0, 2, 0, 0 },
    { 0, 2, 2, 2, 0 },
    { 2, 2, 2, 2, 2 },
    { 0, 2, 2, 2, 0 },
    { 0, 0, 2, 0, 0 },
  }
};

const Sprite<bulletSizeX, bulletSizeY> bulletNoBlock = {
  .data = {
    { 0, 0, 3, 0, 0 },
    { 0, 3, 3, 3, 0 },
    { 3, 3, 3, 3, 3 },
    { 0, 3, 3, 3, 0 },
    { 0, 0, 3, 0, 0 },
  }
};

const Sprite<bulletSizeX, bulletSizeY> bulletSlowHighDamage = {
  .data = {
    { 0, 0, 1, 0, 0 },
    { 0, 1, 1, 1, 0 },
    { 1, 1, 1, 1, 1 },
    { 0, 1, 1, 1, 0 },
    { 0, 0, 1, 0, 0 },
  }
};
const Sprite<bulletSizeX, bulletSizeY> bulletFastLowDamage = {
  .data = {
    { 0, 0, 4, 0, 0 },
    { 0, 4, 4, 4, 0 },
    { 4, 4, 4, 4, 4 },
    { 0, 4, 4, 4, 0 },
    { 0, 0, 4, 0, 0 },
  }
};

const Sprite<bulletSizeX, bulletSizeY>& GetBulletTypeSprite(BulletType type) {
  switch (type) {
    case BulletType::Normal:
      return bulletNormal;
    case BulletType::NoBlock:
      return bulletNoBlock;
    case BulletType::SlowHighDamage:
      return bulletSlowHighDamage;
    case BulletType::FastLowDamage:
      return bulletFastLowDamage;
  }
}

Sprite<shieldSizeX, shieldSizeY> shieldVertical = {
  .data = {
    { 2, 2 },
    { 2, 2 },
    { 2, 2 },
    { 2, 2 },
    { 2, 2 },
    { 2, 2 },
    { 2, 2 },
    { 2, 2 },
    { 2, 2 },
    { 2, 2 },
  }
};

Sprite<shieldSizeY, shieldSizeX> shieldHorizontal = shieldVertical.GetRotatedSprite();



const char* difficultyName(Difficulty diff) {
  switch(diff) {
    case Difficulty::Easy:
      return "ESY";
    case Difficulty::Medium:
      return "MED";
    case Difficulty::Hard:
      return "HRD";
    default:
      return "UNK";
  }
}

// Saves saved data into EEPROM
void EEPROMSave() {
  int idx = EEPROMOffset;
  EEPROM.put(idx, correctSaveChecksum);
  idx += sizeof(correctSaveChecksum);
  EEPROM.put(idx, currentDifficulty);
  idx += sizeof(currentDifficulty);
  EEPROM.put(idx, leaderboard);
  idx += sizeof(leaderboard);
}
// Loads saved data into EEPROM. Does not load if checksum mismatch
void EEPROMLoad() {
  int idx = EEPROMOffset;
  uint64_t checksum;
  EEPROM.get(idx, checksum);
  if(checksum == correctSaveChecksum) {
    idx += sizeof(correctSaveChecksum);
    EEPROM.get(idx, currentDifficulty);
    idx += sizeof(currentDifficulty);
    EEPROM.get(idx, leaderboard);
    idx += sizeof(leaderboard);
  }
}

void addLeaderboardEntry(Difficulty diff, uint32_t score) {
  // find the first element which is smaller or equal to the score and insert it at that position

  for(uint8_t i = 0; i < leaderboard.Size();i++) {
    if(score >= leaderboard[i].score) {
      leaderboard.InsertAt(i, leaderboardEntry{diff, score});
      return;
    }
  }
  if(leaderboard.Size() != leaderboard.Capacity) {
    leaderboard.PushBack(leaderboardEntry{diff, score});
  }
  
}

void onTimerTrigger() {
  if(currentScene == SceneType::Ingame) {
    // adds the base speed ontop
    speedMultiplier += 1;
  }
}

Direction getJoystickDirection() {
  int horizontal = analogRead(horz);
  int vertical = analogRead(vert);

  if (horizontal < 400) {
    return Direction::Right;
  } else if (horizontal > 600) {
    return Direction::Left;
  }

  else if (vertical > 600) {
    return Direction::Down;
  } else if (vertical < 400) {
    return Direction::Up;
  } else {
    return Direction::None;
  }
}

BulletType generateBulletType() {
  int weight = random(0, totalBulletWeights);
  uint8_t weightTest = bulletWeights[uint8_t(BulletType::Normal)];
  if(weight < weightTest) {
    return BulletType::Normal;
  }
  weightTest += bulletWeights[uint8_t(BulletType::SlowHighDamage)];
  if(weight < weightTest) {
    return BulletType::SlowHighDamage;
  }
  weightTest += bulletWeights[uint8_t(BulletType::FastLowDamage)];
  if(weight < weightTest) {
    return BulletType::FastLowDamage;
  }
  else {
    return BulletType::NoBlock;
  }
}

BulletDirection generateBulletSpawnDirection() {
  // If we are at the end of a cycle, repopulate it with all directions
  if(bulletSpawnCycle.Size() == 0) {
    bulletSpawnCycle.PushBack(BulletDirection::Left);
    bulletSpawnCycle.PushBack(BulletDirection::Right);
    bulletSpawnCycle.PushBack(BulletDirection::Up);
    bulletSpawnCycle.PushBack(BulletDirection::Down);
  }
  long indx = random(0, bulletSpawnCycle.Size());
  BulletDirection out = bulletSpawnCycle.PopIndex(indx);
  return out;
}

void onPlayerHit(const Bullet& bullet, uint8_t bulletIndex) {
    if(bullet.type != BulletType::NoBlock) {
      uint8_t damage = bulletDamage[uint8_t(bullet.type)];
      health -= damage;
      healthHasChanged = true;
      PlayerHitSound();
    }
    else {
      setNewScore(currentScore + 1);
      PlayerHitNoDamageSound();
    }
    playerNeedsRedraw = true;
    deletedBullets.PushBack(bullet);
    bullets.DeleteUnsafe(bulletIndex);
}
void onShieldHit(const Bullet& bullet, uint8_t bulletIndex) {
    if(bullet.type == BulletType::NoBlock) {
      uint8_t damage = bulletDamage[uint8_t(bullet.type)];
      health -= damage;
      healthHasChanged = true;
      PlayerHitSound();
    }
    else {
      setNewScore(currentScore + 1);
      PlayBlockSound();
    }
    shieldNeedsRedraw = true;
    deletedBullets.PushBack(bullet);
    bullets.DeleteUnsafe(bulletIndex);
}

void drawRectangle(const Rectangle& rectangle, SoftwareColor color) {
  int xStart = rectangle.topLeftCorner.x;
  int yStart = rectangle.topLeftCorner.y;
  int xSize = rectangle.XSize();
  int ySize = rectangle.YSize();
  int hrwdColor = SoftwareColorToHardwareColor(color);
  tft.fillRect(
    xStart,
    yStart,
    xSize,
    ySize,
    hrwdColor);
}

template<uint8_t XDim, uint8_t YDim>
void drawSprite(int x, int y, const Sprite<XDim, YDim>& sprite, int pixelOverride = 0) {
  // in case we want to use a different pixel multi (like in logo)
  int scale = (pixelOverride > 0) ? pixelOverride : pixel_multiplier;

  for (int row = 0; row < YDim; row++) {
    for (int col = 0; col < XDim; col++) {
      int colorID = SoftwareColorToHardwareColor(SoftwareColor(sprite.data[row][col]));
      tft.fillRect(
        x + col * scale,
        y + row * scale,
        scale,
        scale,
        colorID);
    }
  }
}

void clearOldSpritesFromScreen() {
  // Remove bullets which has moved since last draw update
  bullets.ForEachItem([&](const Bullet& bullet) {
    if (bullet.needsRedraw) {
      const Sprite<bulletSizeX, bulletSizeY>& bulletSprite = GetBulletTypeSprite(bullet.type);
      Rectangle bulletBoundingBox = bulletSprite.GetBoundingBox(bullet.lastDrawPosition.x, bullet.lastDrawPosition.y);
      drawRectangle(bulletBoundingBox, SoftwareColor::Black);
    }
  });
  // Remove all bullets in the deletedBullets array and clear it
  for (uint8_t idx = 0; idx < deletedBullets.Size(); idx++) {
    const auto& bullet = deletedBullets[idx];
    const Sprite<bulletSizeX, bulletSizeY>& bulletSprite = GetBulletTypeSprite(bullet.type);
    Rectangle bulletBoundingBox = bulletSprite.GetBoundingBox(bullet.lastDrawPosition.x, bullet.lastDrawPosition.y);
    drawRectangle(bulletBoundingBox, SoftwareColor::Black);
  }
  deletedBullets.Clear();
  // Remove old shield
  if (shieldNeedsRedraw && lastDrawnShieldState.direction != Direction::None) {
    drawRectangle(lastDrawnShieldState.position, SoftwareColor::Black);
  }
  // The player cannot move so no need to un-draw that
}

void processJoystickInput(Direction joystickDirection) {
  // Shield needs redrawing. This function shall only be called if the new joystick direction is diffrent than the previous one
  shieldNeedsRedraw = true;
  switch (joystickDirection) {
    // Set the shield position depending on the sprite bounding box
    case Direction::Left:
    {
      int x = (heartDrawPosX)-shieldOffsetFromPlayer * pixel_multiplier;
      int y = (heartDrawPosY)-shieldSizeY / 2;
      currentShieldState.position = shieldVertical.GetBoundingBox(x, y);
      break;
    }
    case Direction::Right:
    {
      int x = (heartDrawPosX + heartSizeX * pixel_multiplier) + shieldOffsetFromPlayer * pixel_multiplier - shieldSizeX * pixel_multiplier;
      int y = (heartDrawPosY)-shieldSizeY / 2;
      currentShieldState.position = shieldVertical.GetBoundingBox(x, y);
      break;
    }
    case Direction::Up:
    {
      int x = (heartDrawPosX)-shieldSizeX * pixel_multiplier / 2;
      int y = (heartDrawPosY)-shieldOffsetFromPlayer * pixel_multiplier;
      currentShieldState.position = shieldHorizontal.GetBoundingBox(x, y);
      break;
    }
    case Direction::Down:
    {
      int x = (heartDrawPosX)-shieldSizeX * pixel_multiplier / 2;
      int y = (heartDrawPosY + heartSizeY * pixel_multiplier) + shieldOffsetFromPlayer * pixel_multiplier - shieldSizeX * pixel_multiplier;
      currentShieldState.position = shieldHorizontal.GetBoundingBox(x, y);
      break;
    }
    case Direction::None:
    {
      break;
    }
  }
  currentShieldState.direction = joystickDirection;
}


// function to initialize play area
void playArea() {
  // play area
  tft.fillScreen(ILI9341_WHITE);
  tft.fillRect(heartMidpointX - (playAreaX / 2), heartMidpointY - (playAreaY / 2), playAreaX, playAreaY, ILI9341_BLACK);
  tft.fillRect(20, 30, 10, 10, ILI9341_RED);
  tft.fillRect(280, 30, 10, 10, ILI9341_RED);
  // draw inital health
  //tft.setCursor(42, 0);
  //tft.setTextColor(ILI9341_WHITE);
  //tft.setTextSize(2);
  //tft.print("HP: ");
  //tft.print(health);
}


struct MenuItem {
  const char* name;
  void (*onClick)();

};

struct Menu {
  MenuItem* options;
  uint8_t optionCount = 0;
  uint8_t cursorPosition = 0;
  bool cursorPosChanged = true; // Start 
  Direction lastJoystickDirection = Direction::None;
  Menu(MenuItem* opt, uint8_t optCount) {
    options = opt;
    optionCount = optCount;
    cursorPosition = 0;
    cursorPosChanged = true;
    Direction lastJoystickDirection = Direction::None;
  }
  void OnButtonPress() {
    options[cursorPosition].onClick();
  }
  void OnJoystickMove(Direction direction) {
    if(direction != lastJoystickDirection) {
      lastJoystickDirection = direction;
      if (direction == Direction::Up) {
        if(cursorPosition == 0) {
          // Cant move further up, so go back to the bottom
          cursorPosChanged = true;
          cursorPosition = optionCount - 1;
        }
        else {
          cursorPosChanged = true;
          cursorPosition--;
        }
      } 
      else if (direction == Direction::Down) {
        if(cursorPosition >= optionCount - 1) {
          // Cant move further down, so go back to the top
          cursorPosChanged = true;
          cursorPosition = 0;
        }
        else {
          cursorPosChanged = true;
          cursorPosition++;
        }
      }
    }
  }
  // Should be called once a menu is opened, or re-opened from another scene
  void InitMenu() {
    // Set these to their default position
    cursorPosition = 0;
    cursorPosChanged = true;
    lastJoystickDirection = Direction::None;
    tft.setTextSize(2);
    // draw the menu items only once when the menu first opens
    for (int a = 0; a < optionCount; a++) {
      tft.setCursor(0, 50 + (a * 60));
      tft.print(options[a].name);
    }
  }
  // Should be called each frame
  void DisplayMenu() {
    if (cursorPosChanged) {
      cursorPosChanged = false;
      tft.setTextColor(ILI9341_WHITE);
      tft.setTextSize(2);
      // only update the small cursor spot next to each item
      for (int a = 0; a < optionCount; a++) {
        int textWidth = strlen(options[a].name) * 12;  // 6px base width * textSize 2
        int yPos = 50 + (a * 60);

        if (cursorPosition == a) {
          tft.setCursor(textWidth, yPos);
          tft.print(" <");
        } else {
          tft.fillRect(textWidth, yPos, 24, 16, ILI9341_BLACK);
        }
      }
    }
  }
};


// Menu definitions
void mainMenuPlayOnClick() {
  switchScene(SceneType::Ingame);
}
void mainMenuDifficultyOnClick() {
  switchScene(SceneType::DifficultyMenu);
}
void mainMenuLeaderboardOnClick() {
  switchScene(SceneType::Leaderboard);
}
// menu screen items
MenuItem mainMenuOptions[3]{
  {"Play", mainMenuPlayOnClick },
  {"Difficulty", mainMenuDifficultyOnClick },
  {"Leaderboard", mainMenuLeaderboardOnClick }
};


void LeaderboardBackOnClick() {
  switchScene(SceneType::MainMenu);
}
// menu screen items
MenuItem leaderboardOptions[1]{
  {"Go back", LeaderboardBackOnClick },
};

void diffMenuEasyOnClick() {
  currentDifficulty = Difficulty::Easy;
  EEPROM.put(EEPROMOffset, currentDifficulty);
  switchScene(SceneType::MainMenu);
}

void diffMenuMediumOnClick() {
  currentDifficulty = Difficulty::Medium;
  EEPROM.put(EEPROMOffset, currentDifficulty);
  switchScene(SceneType::MainMenu);
}
void diffMenuHardOnClick() {
  currentDifficulty = Difficulty::Hard;
  EEPROM.put(EEPROMOffset, currentDifficulty);
  switchScene(SceneType::MainMenu);
}

// difficulty screen items
MenuItem diffMenuOptions[3]{
  {"Easy", diffMenuEasyOnClick },
  {"Medium", diffMenuMediumOnClick },
  {"Hard", diffMenuHardOnClick}
};

void gameOverTryAgainOnClick() {
  switchScene(SceneType::Ingame);
}
void gameOverMainMenuOnClick() {
  switchScene(SceneType::MainMenu);
}

// game over screen items
MenuItem gameOverOptions[2] = {
  {"Try Again", gameOverTryAgainOnClick },
  {"Main Menu", gameOverMainMenuOnClick }
};


Menu mainMenu(
  mainMenuOptions,
  sizeof(mainMenuOptions) / sizeof(mainMenuOptions[0])
);

Menu leaderboardMenu(
  leaderboardOptions,
  sizeof(leaderboardOptions) / sizeof(leaderboardOptions[0])
);

Menu difficultyMenu(
  diffMenuOptions,
  sizeof(diffMenuOptions) / sizeof(diffMenuOptions[0])
);
Menu gameOverMenu(
  gameOverOptions,
  sizeof(gameOverOptions) / sizeof(gameOverOptions[0])
);

void InitIngameScene() {
  // Render play area once
  playArea();
  // Draw the score and health text (we should only need to draw this once)
  drawHealthText();
  drawScoreText();
  // Reset generic gamestate variables
  currentScore = 0;
  healthHasChanged = true; // start true so it will render it at the start
  scoreHasChanged = true;
  playerNeedsRedraw = true;
  shieldNeedsRedraw = true;
  currentShieldState = {};
  lastDrawnShieldState = {};
  lastJoystickDirection = Direction::None;
  bullets.Clear();
  deletedBullets.Clear();
  //Setup the spawn cycle to hold all 4 directions at the start
  bulletSpawnCycle.Clear();
  bulletSpawnCycle.PushBack(BulletDirection::Left);
  bulletSpawnCycle.PushBack(BulletDirection::Right);
  bulletSpawnCycle.PushBack(BulletDirection::Up);
  bulletSpawnCycle.PushBack(BulletDirection::Down);
  // Reset game variables dependent on difficulty to the current difficulty
  switch(currentDifficulty) {
  case Difficulty::Easy:
    bulletRate = 12;
    Timer1.setPeriod(easySpeedDoubleTime);
    health = 15;
    break;
  case Difficulty::Medium:
    bulletRate = 11;
    Timer1.setPeriod(normalSpeedDoubleTime);
    health = 10;
    break;
  case Difficulty::Hard:
    bulletRate = 10;
    Timer1.setPeriod(hardSpeedDoubleTime);
    health = 6;
    break;
  }
  Timer1.restart(); // restart timer when game begins
  noInterrupts();
  speedMultiplier = 1;
  interrupts();
}
void InitMainMenuScene() {
  // draw logo in the main menu
  drawSprite(192, 72, heart, 12);
  mainMenu.InitMenu();
}
void InitDifficultyMenuScene() {
  difficultyMenu.InitMenu();
}
void InitLeaderboardMenuScene() {
  tft.setTextSize(2);
  // draw each item of the leaderboard to the right
  for(int idx = 0; idx < leaderboard.Size();idx++) {
    static char strResult[32]; // 32 chars should be more than enough for this
    // use custom postfix (eg. "1st", "2nd", "3rd" depending on the index)

    const leaderboardEntry& entry = leaderboard[idx];
    switch(idx) {
      case 0:
        sprintf(strResult, "1st: %d", entry.score);
        break;
      case 1:
        sprintf(strResult, "2nd: %d", entry.score);
        break;
      case 2:
        sprintf(strResult, "3rd: %d", entry.score);
        break;
      default:
        sprintf(strResult, "%dth: %d", idx + 1, entry.score);
        break;
    }
    tft.setCursor(160, 16 + (idx * 26));
    tft.print(strResult);
  }
  leaderboardMenu.InitMenu();
}

void InitGameOverScene() {
  // draw the "Dead" text
  tft.setCursor(140, 110);
  tft.setTextColor(ILI9341_WHITE);
  tft.setTextSize(4);
  tft.print("Dead :(");
  gameOverMenu.InitMenu();
}

void switchScene(SceneType type) {
  // placeholder to clear previous draws
  tft.fillScreen(ILI9341_BLACK);
  switch(type) {
    case SceneType::MainMenu:
      InitMainMenuScene();
      break;
    case SceneType::DifficultyMenu:
      InitDifficultyMenuScene();
      break;
    case SceneType::Leaderboard:
      InitLeaderboardMenuScene();
      break;
    case SceneType::Ingame:
      InitIngameScene();
      break;
    case SceneType::GameOver:
      InitGameOverScene();
      break;
  }
  currentScene = type;
}

void drawSpritesToScreen() {
  // draw bullets, if they need to be
  bullets.ForEachItem([&](Bullet& bullet) {
    if(bullet.needsRedraw) {
      bullet.needsRedraw = false;
      const auto& bulletSprite = GetBulletTypeSprite(bullet.type);
      drawSprite(bullet.position.x, bullet.position.y, bulletSprite);
      bullet.lastDrawPosition = bullet.position;
    }
  });
  if(shieldNeedsRedraw) {
    shieldNeedsRedraw = false;
    const auto& shield = currentShieldState;
    // draw shield. Use vertical sprite of facing left/Right, and horizontal sprite if facing up/down
    switch (shield.direction) {
      case Direction::Left:
      case Direction::Right:
        drawSprite(shield.position.topLeftCorner.x, shield.position.topLeftCorner.y, shieldVertical);
        lastDrawnShieldState = currentShieldState;
        break;
      case Direction::Up:
      case Direction::Down:
        drawSprite(shield.position.topLeftCorner.x, shield.position.topLeftCorner.y, shieldHorizontal);
        lastDrawnShieldState = currentShieldState;
        break;
      case Direction::None:
        break;
    }
  }
  
  // Draw the player
  if(playerNeedsRedraw) {
    playerNeedsRedraw = false;
    drawSprite(heartDrawPosX, heartDrawPosY, heart);
  }
}

void updateBulletPosition(Bullet& bullet) {
  // mark this needs to be redrawn on next frame
  bullet.needsRedraw = true;
  // Disable interupt while it is reading the variable which it will modify
  noInterrupts();
  uint8_t speed = bulletSpeed[uint8_t(bullet.type)] * speedMultiplier;
  interrupts();
  switch (bullet.direction) {
    case BulletDirection::Left:
      bullet.position.x += speed;
      break;
    case BulletDirection::Right:
      bullet.position.x -= speed;
      break;
    case BulletDirection::Up:
      bullet.position.y += speed;
      break;
    case BulletDirection::Down:
      bullet.position.y -= speed;
      break;
  }
}

Bullet InitBullet(BulletDirection direction, BulletType type) {
  Vector16 position;
  switch (direction) {
    case BulletDirection::Left:
      position.x = playAreaStartX;
      position.y = heartMidpointY - (bulletSizeY * pixel_multiplier / 2);
      break;
    case BulletDirection::Right:
      position.x = playAreaEndX - bulletSizeX;  // offset since it draws towards the right
      position.y = heartMidpointY - (bulletSizeY * pixel_multiplier / 2);
      break;
    case BulletDirection::Up:
      position.x = heartMidpointX - (bulletSizeX * pixel_multiplier / 2);
      position.y = playAreaStartY;
      break;
    case BulletDirection::Down:
      position.x = heartMidpointX - (bulletSizeX * pixel_multiplier / 2);
      position.y = playAreaEndY - bulletSizeY;
      break;
  }
  Bullet bullet{};
  bullet.lastDrawPosition = Vector16{ -1, -1 };
  bullet.position = position;
  bullet.direction = direction;
  bullet.type = type;
  bullet.needsRedraw = true;
  return bullet;
}
void setNewScore(uint32_t newScore) {
  currentScore = newScore;
  scoreHasChanged = true;
}

void drawScoreText() {
    tft.setTextColor(ILI9341_WHITE);
    tft.setTextSize(1);
    // Get text bounds so we know where to draw hp value next to it
    tft.getTextBounds(scoreText, scoreDrawPosition.x, scoreDrawPosition.y, &scoreTextBounds.topLeftCorner.x, &scoreTextBounds.topLeftCorner.y, &scoreTextBounds.bottomRightCorner.x,  &scoreTextBounds.bottomRightCorner.y);
    // Add the coords since it outputs the size rather than the end vector
    scoreTextBounds.bottomRightCorner.x += scoreTextBounds.topLeftCorner.x;
    scoreTextBounds.bottomRightCorner.y += scoreTextBounds.topLeftCorner.y;
    tft.setCursor(scoreDrawPosition.x, scoreDrawPosition.y);
    tft.print(scoreText);
}

void drawCurrentScore() {
  if (scoreHasChanged) {
    scoreHasChanged = false;
    tft.setTextColor(ILI9341_WHITE);
    tft.setTextSize(1);
    // Draw the health value to the right of the health text
    int16_t scoreTextXSize = scoreTextBounds.XSize();
    int16_t scoreTextYSize = scoreTextBounds.YSize();
    int16_t scoreValueXDrawPos = scoreTextBounds.topLeftCorner.x + scoreTextXSize + scoreValueOffset;
    int16_t scoreValueYDrawPos = scoreTextBounds.topLeftCorner.y;
    // Convert healthvalue to a c-string, then grab the text bounds so we know what to un-draw when health changes
    char scoreValue[12];
    snprintf(scoreValue, sizeof(scoreValue), "%d", currentScore);
    tft.getTextBounds(scoreValue, scoreValueXDrawPos, scoreValueYDrawPos, &scoreValueBounds.topLeftCorner.x, &scoreValueBounds.topLeftCorner.y, &scoreValueBounds.bottomRightCorner.x,  &scoreValueBounds.bottomRightCorner.y);
     // Add the coords since it outputs the size rather than the end vector
    scoreValueBounds.bottomRightCorner.x += scoreValueBounds.topLeftCorner.x;
    scoreValueBounds.bottomRightCorner.y += scoreValueBounds.topLeftCorner.y;
    tft.setCursor(scoreValueXDrawPos, scoreValueYDrawPos);
    tft.print(scoreValue);
  }
}

void undrawCurrentScore() {
  if (scoreHasChanged) {
    drawRectangle(scoreValueBounds, SoftwareColor::Black);
  }
}


void drawHealthText() {
    tft.setTextColor(ILI9341_WHITE);
    tft.setTextSize(2);
    // Get text bounds so we know where to draw hp value next to it
    tft.getTextBounds(healthText, healthDrawPosition.x, healthDrawPosition.y, &healthTextBounds.topLeftCorner.x, &healthTextBounds.topLeftCorner.y, &healthTextBounds.bottomRightCorner.x,  &healthTextBounds.bottomRightCorner.y);
    // Add the coords since it outputs the size rather than the end vector
    healthTextBounds.bottomRightCorner.x += healthTextBounds.topLeftCorner.x;
    healthTextBounds.bottomRightCorner.y += healthTextBounds.topLeftCorner.y;
    tft.setCursor(healthDrawPosition.x, healthDrawPosition.y);
    tft.print(healthText);
}

void undrawCurrentHealth() {
  if (healthHasChanged) {
    drawRectangle(healthValueBounds, SoftwareColor::Black);
  }
}

void drawCurrentHealth() {
  if (healthHasChanged) {
    healthHasChanged = false;
    tft.setTextColor(ILI9341_WHITE);
    tft.setTextSize(2);
    // Draw the health value to the right of the health text
    int16_t hpTextXSize = healthTextBounds.XSize();
    int16_t hpTextYSize = healthTextBounds.YSize();
    int16_t hpValueXDrawPos = healthTextBounds.topLeftCorner.x + hpTextXSize + healthValueOffset;
    int16_t hpValueYDrawPos = healthTextBounds.topLeftCorner.y;
    // Convert healthvalue to a c-string, then grab the text bounds so we know what to un-draw when health changes
    char healthValue[12];
    snprintf(healthValue, sizeof(healthValue), "%d", health);
    tft.getTextBounds(healthValue, hpValueXDrawPos, hpValueYDrawPos, &healthValueBounds.topLeftCorner.x, &healthValueBounds.topLeftCorner.y, &healthValueBounds.bottomRightCorner.x,  &healthValueBounds.bottomRightCorner.y);
     // Add the coords since it outputs the size rather than the end vector
    healthValueBounds.bottomRightCorner.x += healthValueBounds.topLeftCorner.x;
    healthValueBounds.bottomRightCorner.y += healthValueBounds.topLeftCorner.y;
    tft.setCursor(hpValueXDrawPos, hpValueYDrawPos);
    tft.print(healthValue);
  }
}

void difficultyMenuLoop() {
  while (currentScene == SceneType::DifficultyMenu) {
    Direction joystickDirection = getJoystickDirection();
    difficultyMenu.OnJoystickMove(joystickDirection);
    difficultyMenu.DisplayMenu();
    int button = digitalRead(SEL_PIN);
    if(button == LOW) {
      difficultyMenu.OnButtonPress();
    }
  }
}

void mainMenuLoop() {
  //menu screen
  while (currentScene == SceneType::MainMenu) {
    Direction joystickDirection = getJoystickDirection();
    mainMenu.OnJoystickMove(joystickDirection);
    mainMenu.DisplayMenu();
    // The button itself could probably be an interrupt
    int button = digitalRead(SEL_PIN);
    if(button == LOW) {
      mainMenu.OnButtonPress();
    }
    //leaderboard
  }
}

void ingameLoop() {
  // game loop
  while (currentScene == SceneType::Ingame) {

    unsigned long miliseconds = millis();
    // Check if it's time for a controls (joystick) update, and shift the shield accordingly
    if (miliseconds - lastControlsUpdate >= controlsUpdateInterval) {
      // Get direction of the joystick
      Direction joystickDirection = getJoystickDirection();

      if (joystickDirection != lastJoystickDirection) {
        lastJoystickDirection = joystickDirection;
        processJoystickInput(joystickDirection);
      }
    }
    // Check if it's time for a bullet update
    if (miliseconds - lastBulletUpdate >= bulletUpdateInterval) {
      lastBulletUpdate = miliseconds;
      bulletUpdateCounter++;
      //spawns new bullet after n bullet updates
      if (bulletUpdateCounter == bulletRate) {
        bulletUpdateCounter = 0;
        BulletDirection bulletDirection = generateBulletSpawnDirection();
        BulletType type = generateBulletType();
        // If not enough space, it will not insert it
        bullets.Add(InitBullet(bulletDirection, type));
      }
      // Bullet position update, and collition checks
      for (int i = 0; i < bullets.Size(); i++) {
        if(bullets.IndexValid(i)) {
          Bullet& bullet = bullets.Get(i);
          updateBulletPosition(bullet);
          const Sprite<bulletSizeX, bulletSizeY>& bulletSprite = GetBulletTypeSprite(bullet.type);
          Rectangle bulletBoundingBox = bulletSprite.GetBoundingBox(bullet.position.x, bullet.position.y);

          bool collidesWithShield = currentShieldState.direction != Direction::None && bulletBoundingBox.RectCollisionCheck(currentShieldState.position);
          if (collidesWithShield) {
            onShieldHit(bullet, i);
            continue;
          }
          Rectangle playerBoundingBox = bulletSprite.GetBoundingBox(heartDrawPosX, heartDrawPosY);
          bool collidesWithPlayer = bulletBoundingBox.RectCollisionCheck(playerBoundingBox);
          if (collidesWithPlayer) {
            onPlayerHit(bullet, i);
            continue;
          }
        }        
      }
      // Check player health
      if (health <= 0) {
        // add leaderboard entry, and save it to EEPROM, and switch to game over
        addLeaderboardEntry(currentDifficulty, currentScore);
        EEPROMSave();
        switchScene(SceneType::GameOver);
        break;
      }
    }
    // Render things to the screen if it's time for a frame update. Only things which have changed since last frame update will actually be re-drawn
    if (miliseconds - lastFrame >= msPerFrame) {
      lastFrame = miliseconds;
      // Clear old things
      clearOldSpritesFromScreen();
      undrawCurrentHealth();
      undrawCurrentScore();

      // then draw the new ones
      drawSpritesToScreen();
      // Draw the hp and score amounts, if it has changed
      drawCurrentHealth();
      drawCurrentScore();
    }
  }
}
void gameOverLoop() {

  while (currentScene == SceneType::GameOver) {
    gameOverMenu.DisplayMenu();
    Direction joystickDirection = getJoystickDirection();
    gameOverMenu.OnJoystickMove(joystickDirection);
    // The button itself could probably be an interrupt
    int button = digitalRead(SEL_PIN);
    if(button == LOW) {
      gameOverMenu.OnButtonPress();
    }
  }
}

void leaderboardLoop() {

  while (currentScene == SceneType::Leaderboard) {
    leaderboardMenu.DisplayMenu();
    Direction joystickDirection = getJoystickDirection();
    leaderboardMenu.OnJoystickMove(joystickDirection);
    // The button itself could probably be an interrupt
    int button = digitalRead(SEL_PIN);
    if(button == LOW) {
      leaderboardMenu.OnButtonPress();
    }
  }
}

void setup() {
  Serial.begin(9600);

  // rng for bullet direction and bullet type
  randomSeed(analogRead(A3));
  Timer1.initialize(normalSpeedDoubleTime); // will get overwritten by difficulty when starting game
  Timer1.attachInterrupt(onTimerTrigger); // run the timer interrupt

  pinMode(vert, INPUT);
  pinMode(horz, INPUT);
  pinMode(BuzzerPin, OUTPUT);
  pinMode(SEL_PIN, INPUT_PULLUP);

  // get the saved EEPROM values (wont not load if the checksum mismatches)
  EEPROMLoad();
  // Default difficulty to medium incase there are some previous garbage data which does not map to a difficulty
  switch(currentDifficulty) {
    case Difficulty::Easy:
    case Difficulty::Medium:
    case Difficulty::Hard:
      break;
    default:
      currentDifficulty = Difficulty::Medium;
      break;
  }
  // Start the display
  tft.begin();

  // Set screen orientation
  tft.setRotation(1);

  // We start on the main menu
  switchScene(SceneType::MainMenu);
}

void loop() {
  // State machine keeping track of which scene we're in, and dispatching the appropriate logic. The current scene may change inside one of these functions
  switch(currentScene) {
    case SceneType::MainMenu:
      mainMenuLoop();
      break;
    case SceneType::DifficultyMenu:
      difficultyMenuLoop();
      break;
    case SceneType::Leaderboard:
      leaderboardLoop();
      break;
    case SceneType::Ingame:
      ingameLoop();
      break;
    case SceneType::GameOver:
      gameOverLoop();
      break;
  }
}