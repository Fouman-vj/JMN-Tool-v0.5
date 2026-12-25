#pragma once
// Ein per Drag & Drop gezogener Song (Liste -> Liste zum Umsortieren, Liste -> Spur zum Laden)
#include <imgui.h>
#include <cstdio>
#include <string>

namespace mp
{
struct SongDrag   // ImGui kopiert die Bytes: daher nur einfache Felder, kein std::string
{
    static constexpr const char* kType = "SONG";
    int index = -1; double bpm = 0; char path[1024] = {};

    static SongDrag make (int index, double bpm, const std::string& file)
    {
        SongDrag s; s.index = index; s.bpm = bpm;
        std::snprintf (s.path, sizeof s.path, "%s", file.c_str());
        return s;
    }

    // innerhalb von BeginDragDropTarget() aufrufen; true, sobald losgelassen wird
    static bool accept (SongDrag& out)
    {
        const ImGuiPayload* p = ImGui::AcceptDragDropPayload (kType);
        if (p == nullptr || p->DataSize != (int) sizeof (SongDrag)) return false;
        out = *static_cast<const SongDrag*> (p->Data);
        return true;
    }
};
}
