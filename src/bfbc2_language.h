#pragma once

#include <array>
#include <string>

// The game's languages, for the launcher, the Escape menu and the game. Uses
// no SDK, so that the launcher can include it.
namespace bfbc2 {

struct GameLanguage {
  // The console's number for the language, which is the cvar user_language.
  int id;
  // The game's own name for it, as in Game.EnabledLanguages.
  const char* name;
  // The parts of the package names. The game has no Japanese speech and
  // speaks English there.
  const char* text_code;
  const char* speech_code;
};

inline constexpr std::array<GameLanguage, 8> kGameLanguages = {{
    {1, "English", "us", "en"},
    {4, "French", "fr", "fr"},
    {3, "German", "de", "de"},
    {6, "Italian", "it", "it"},
    {2, "Japanese", "jp", "en"},
    {11, "Polish", "pl", "pl"},
    {12, "Russian", "ru", "ru"},
    {5, "Spanish", "es", "es"},
}};
inline constexpr const GameLanguage& kEnglish = kGameLanguages[0];

inline constexpr const GameLanguage* FindGameLanguage(int id) {
  for (const GameLanguage& language : kGameLanguages) {
    if (language.id == id) {
      return &language;
    }
  }
  return nullptr;
}

// Whether a copy of the game has the texts and the speech of a language. Asks
// for paths such as "dist/xenon/streaming_vo_de-00.fbrb".
template <typename FileExists>
bool HasLanguageFiles(const GameLanguage& language, FileExists&& file_exists) {
  const std::string texts = language.text_code;
  const std::string speech = language.speech_code;
  return file_exists("dist/xenon/menu/shared/fonts_" + texts + "-00.fbrb") &&
         file_exists("dist/xenon/menu/shared/fonts_sd_" + texts + "-00.fbrb") &&
         file_exists("dist/xenon/streaming_vo_" + speech + "-00.fbrb");
}

}  // namespace bfbc2
