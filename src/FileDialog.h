#pragma once
#include <cstdio>
#include <string>

namespace mp
{
// Dateiauswahl-Fenster (zenity); leer bei Abbruch oder wenn zenity fehlt. Titel und Filter sind feste Texte (gehen an die Shell).
inline std::string chooseFile (const std::string& title, const std::string& filter)
{
    std::string path;
    const std::string cmd = "zenity --file-selection --title='" + title + "' --file-filter='" + filter + "'";
    if (FILE* p = popen (cmd.c_str(), "r"))
    {
        char buf[4096];
        if (std::fgets (buf, sizeof buf, p)) path = buf;
        pclose (p);
    }
    if (! path.empty() && path.back() == '\n') path.pop_back();
    return path;
}

inline std::string chooseAudioFile() { return chooseFile ("Lied laden", "Audio | *.mp3 *.wav *.flac *.MP3 *.WAV *.FLAC"); }
}
