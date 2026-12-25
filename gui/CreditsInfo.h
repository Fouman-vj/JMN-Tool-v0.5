#pragma once
// (i) in der Tab-Zeile: beim Drueberfahren erscheinen die Quellen aus credits.txt
#include "imgui.h"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

// Zeilenformat: Dateiname | Credit-Text. Gleiche Credits (viele Shorts, eine Quelle) erscheinen nur einmal.
inline std::vector<std::string> loadCredits()
{
    const char* h = std::getenv ("HOME");
    std::ifstream f (std::string (h ? h : ".") + "/Programme/JMN Tool v0.5/shorts2/credits.txt");
    if (! f) { f.clear(); f.open ("credits.txt"); }   // sonst im aktuellen Ordner
    std::vector<std::string> out; std::string line;
    while (std::getline (f, line))
    {
        const size_t bar = line.find ('|');
        if (line.empty() || line[0] == '#' || bar == std::string::npos) continue;
        // ab dem ersten Zeichen nach dem Trennstrich (Titel duerfen selbst '|' enthalten)
        const size_t start = line.find_first_not_of (" \t", bar + 1);
        if (start == std::string::npos) continue;
        std::string text = line.substr (start);
        for (const std::string cut : { " Zugeschnitten.", "\r" })
            for (size_t p; (p = text.find (cut)) != std::string::npos; ) text.erase (p, cut.size());
        if (! text.empty() && text.back() == '.') text.pop_back();
        if (std::find (out.begin(), out.end(), text) == out.end()) out.push_back (text);
    }
    return out;
}

inline void drawCreditsInfo (float rowY)
{
    static const std::vector<std::string> credits = loadCredits();   // einmal beim ersten Anzeigen
    const float r = ImGui::GetFontSize() * .6f;
    // links neben der Anzeige "Audio % CPU %"
    const float right = ImGui::GetIO().DisplaySize.x - ImGui::CalcTextSize ("Audio 100 %   CPU 100 %").x - 34;
    ImGui::SetCursorScreenPos ({ right - 2 * r, rowY + ImGui::GetStyle().FramePadding.y + ImGui::GetFontSize() * .5f - r });
    ImGui::InvisibleButton ("credits", { 2 * r, 2 * r });
    const bool hot = ImGui::IsItemHovered();
    const ImVec2 c (right - r, ImGui::GetItemRectMin().y + r);
    const ImU32 col = hot ? IM_COL32 (255, 255, 255, 255) : IM_COL32 (165, 171, 188, 255);
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddCircle (c, r, col, 0, 1.5f);
    dl->AddText ({ c.x - ImGui::CalcTextSize ("i").x * .5f, c.y - ImGui::GetFontSize() * .5f }, col, "i");
    if (! hot) return;
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos (std::min (800.f, ImGui::GetIO().DisplaySize.x - 60));
    ImGui::TextUnformatted ("Video credits (Clips zugeschnitten)");
    ImGui::Separator();
    if (credits.empty()) ImGui::TextUnformatted ("credits.txt nicht gefunden");
    for (const auto& s : credits) ImGui::TextWrapped ("%s", s.c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}
