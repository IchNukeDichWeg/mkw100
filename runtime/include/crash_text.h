#pragma once

#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>

// What a player reads when the game has to close: what happened and what helps, in plain words. The text for us comes below
// it, and crash_summary.json and the crash logs have all of it.
namespace CrashText {

struct Words {
    std::string_view kind;      // for the MKW100 window, which offers the button that helps
    std::string_view happened;  // empty: nobody knows
    std::string_view advice;
    bool report = true;         // false: the player can put it right alone
};

inline bool Has(std::string_view text, std::string_view part) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; };
    return std::search(text.begin(), text.end(), part.begin(), part.end(),
                       [&](char a, char b) { return lower(a) == lower(b); }) != text.end();
}

inline bool HasAny(std::string_view text, std::initializer_list<std::string_view> parts) {
    return std::any_of(parts.begin(), parts.end(), [&](std::string_view part) { return Has(text, part); });
}

inline Words For(std::string_view category, std::string_view details) {
    // Windows' number for "this page of the program could not be read from the drive".
    if (Has(details, "0xC0000006")) {
        return {"drive", "The drive with the game did not answer any more.",
                "Check the drive and its cable, then start the game again.", false};
    }
    // C++'s, the graphics part's and Windows' words for it.
    const bool noMemory = HasAny(details, {"bad_alloc", "out of memory", "OutOfMemory", "OUT_OF_HOST_MEMORY", "OUT_OF_DEVICE_MEMORY",
                                           "0xC0000017", "0xC000012D", "GetLastError=8)", "GetLastError=14)", "GetLastError=1450)", "GetLastError=1455)"});
    if (Has(category, "saved race")) {
        return {"saved-race", "The saved race could not be loaded.",
                noMemory ? "It is still there. Close other programs, then try again."
                         : "It is still there. If it is on another drive, check that drive and its cable, then try again."};
    }
    if (noMemory) {
        return {"memory", "There was not enough free memory.",
                "Close other programs or choose fewer racers, then start the game again."};
    }
    if (Has(details, "switched back to Automatic")) {
        return {"graphics", "Vulkan does not work on this PC.", "The game uses Direct3D 12 again from now on. Start it again.", false};
    }
    if (HasAny(details, {"No supported graphics backend", "No graphics card driver"})) {
        return {"graphics", "The game found no graphics card that it can use.",
                "Install the newest driver of your graphics card, restart the PC and start the game again. It needs Direct3D 12 or Vulkan."};
    }
    if (HasAny(details, {"Device lost", "DEVICE_LOST", "DEVICE_REMOVED", "DEVICE_HUNG", "DEVICE_RESET"})) {
        return {"graphics", "The graphics card stopped answering.",
                "Start the game again. If that does not help, install the newest driver of your graphics card, and don't overclock it."};
    }
    if (HasAny(category, {"renderer error", "graphics function"})) {
        return {"graphics", "The picture could not be drawn.", "Start the game again. The newest driver of your graphics card may help."};
    }
    if (Has(category, "Config.toml")) {
        return {"settings", "There is a mistake in the game's settings file.",
                "Correct the place named below, then start the game again. Or start MKW100.cmd and press Repair: you get new settings "
                "and keep your saves.", false};
    }
    if (Has(category, "region mismatch")) {
        return {"game-files", "The files of your disc are from another region.",
                "The game needs the version named below. Start MKW100.cmd and press Repair: it helps you to choose the right one.", false};
    }
    if (Has(category, "DVD data")) {
        return {"game-files", "The game can't find the files of your Mario Kart Wii disc.",
                "If they are on a drive that is not connected, connect it. Otherwise start MKW100.cmd and press Repair: your saves and settings stay."};
    }
    if (Has(category, "compressed file")) {
        return {"damaged-file", "One of the game's files is damaged.",
                "If you play with a mod, install the mod again. Otherwise extract your disc again with WiiCompiled."};
    }
    if (Has(category, "NAND")) {
        return {"saves", "The game can't open the folder with your saves.",
                "If it is on a drive that is not connected, connect it. If the folder is gone, start MKW100.cmd and press Repair: you get a new, empty one."};
    }
    if (Has(details, "netplay:")) {
        return {"online", "The online race did not work.",
                "The reason is named below. Check the address and whether the host's game is open, then try again."};
    }
    if (Has(category, "could not start")) return {"start", "The game could not start.", "Start it again."};
    return {"", "", "Start it again."};
}

// "1.3.0+2027-01-03-0123456" is 1.3.0 for the player.
inline std::string Title(std::string_view version) {
    version = version.substr(0, version.find('+'));
    return version.empty() ? "MKW100" : "MKW100 " + std::string(version);
}

inline std::string Window(std::string_view category, std::string_view details) {
    constexpr size_t kMostDetails = 1200;   // more would not fit on a small screen
    const Words words = For(category, details);
    std::string text(words.happened.empty() ? "The game had to close because of an error." : words.happened);
    text.append("\n\n").append(words.advice);
    if (words.report) {
        const bool known = !words.happened.empty() && words.kind != "start";
        text.append(known ? "\n\nDoes it keep happening? Then send us a report, please: start MKW100.cmd, press Copy report (under Help) and paste it here:"
                          : " And please send us a report, so that we can repair it: start MKW100.cmd, press Copy report (under Help) and paste it here:");
        text.append("\ngithub.com/vinichenzo279-wq/mkw100/issues");
    }
    text.append("\n\nTechnical details:\n").append(category.empty() ? "a fatal error occurred" : category);
    if (!details.empty()) {
        text.append("\n").append(details.substr(0, kMostDetails));
        if (details.size() > kMostDetails) text.append(" ...");
    }
    return text;
}

}  // namespace CrashText
