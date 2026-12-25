#pragma once
#include "Util.h"
#include <algorithm>
#include <functional>
#include <vector>
#include <cmath>

namespace mp
{
struct Vec { float x = 0, y = 0; Vec() = default; Vec (float a, float b) : x (a), y (b) {} float getDistanceFrom (Vec o) const { return std::hypot (x - o.x, y - o.y); } };
struct Rect { float w, h; float getWidth() const { return w; } float getHeight() const { return h; } float getCentreX() const { return w / 2; } float getCentreY() const { return h / 2; } };

struct MasterPathGeo
{
    static constexpr float kDefaultBK = .34f;  // Tiefen-Massstab ganz hinten (z = 1); muss zu Space::BK passen (Space uebergibt ihn an make())
    static constexpr float kFarScale  = .5f;   // Perspektiv-Massstab der hinteren Durchgangspunkte A1 / C0 (Lage und Laenge); die Tiefe z ergibt sich daraus (Space-Tiefe, 0 = vorne)
    static constexpr float kFarHeight = .25f;  // Hoehe bei kFarScale relativ zu Bahn B (.25 = ein Viertel so hoch)
    static constexpr float kMainHeight = 1.15f; // Hoehe der Hauptbahn B (Mitte): Faktor auf den Perspektiv-Massstab (1 = wie bisher); hinten folgt mit kFarHeight relativ dazu
    static constexpr float kBandFit    = .90f; // Aussenkante (0 dB) der hinteren Punkte reicht bis zu diesem Anteil des dB-Bands von B (< 1 = ganz innerhalb des Bands von B, vom Betrachter aus)
                                               // Der Abstand zur Bildmitte ergibt sich daraus (siehe make): Abstand = Band(B) * (kBandFit - kFarHeight); aendert man kFarHeight / kMainHeight, bleibt der Pfad im Band
    static constexpr float kDefaultAmpFar = .4f; // Ausschlag (Anteil der Fensterhoehe, 0 dBFS, s = 1); muss zu MasterScope::kAmpFar passen (Aufrufer uebergibt ihn an make())
    static constexpr float kTurnBulge = 0.04f; // wie weit die Pfad-Enden seitlich ueber die Bahn B hinausreichen (Anteil der Breite, Projektion)
    static constexpr float kFarReach  = 1.f;   // Pfadanfang liegt auf der Betrachterebene bei x = -kFarReach (normiert, 1 = linker Rand der Hauptbahn); das Ende spiegelbildlich bei +kFarReach. Groesser = weiter aussen
    static constexpr float kStartY    = .95f;  // Pfadanfang liegt auf der Betrachterebene bei y = -kStartY (Anteil der halben Hoehe, 1 = oberer Rand; Ende spiegelbildlich unten)
    static constexpr float kStartCurve = .4f;  // Wie lange der Bogen vor "hinten rechts" waagrecht (tangential zur Kehre) einlaeuft (Anteil der Strecke Start -> rechts); groesser = rundere, weitere Kurve
    // Verjuengung: Am Anfang (u = uEnd) UND am Ende (u -> 1) schrumpft s weich auf 0 (Glockenform), der Pfad laeuft an beiden Enden in einem Punkt aus.
    // Beide Spitzen sind gleich lang (kEndTaper, in u), die beiden Bogen sind spiegelbildlich.
    static constexpr float kEndTaper = 0.14f;

    using PathFn = std::function<bool (float u, Vec& p, float& s)>;

    struct P3 { float x, y, z; };
    struct Built { std::vector<P3> pts; size_t iNow = 0; };   // iNow = Index des Punkts in der Mitte von Bahn B ("Jetzt")

    static float scaleAt (float z, float bk) { return 1.f / (1.f + z * (1.f / bk - 1.f)); }

    // Normierte 3D-Polylinie des Pfads (x: -1 .. 1 = Rand der Hauptbahn, y: Versatz von der Bildmitte in Anteilen der halben Hoehe in der Vorderebene, z: Tiefe).
    // d0 = (Bildmitte - Fluchtpunkt) / halbe Hoehe, sFar = Massstab der hinteren Durchgangspunkte: daraus ergeben sich die Ebenen-Hoehen von A und C so, dass
    // A auf dem Bildschirm backOffset ueber und C exakt backOffset unter der Mittellinie von B liegt (Spiegelbild, unabhaengig vom Fluchtpunkt).
    static Built build (float d0, float sFar, float zFar, float backOffset)
    {
        Built b;
        auto& pts = b.pts;
        const float R = 1.f, L = -1.f;   // normierte Bahnenden in x
        const float yA = (d0 - backOffset) / sFar - d0, yC = (d0 + backOffset) / sFar - d0;

        auto line = [&] (P3 a, P3 c, int n) { for (int i = 0; i < n; ++i) { const float t = (float) i / n; pts.push_back ({ a.x + (c.x - a.x) * t, a.y + (c.y - a.y) * t, a.z + (c.z - a.z) * t }); } };
        // Kehre: Halbkreis in der Bildebene (x-y), z gleitet weich von a nach c; Ausbauchung in Richtung dir (+1 rechts, -1 links)
        auto turn = [&] (P3 a, P3 c, float dir, int n)
        {
            for (int i = 0; i < n; ++i)
            {
                const float t = (float) i / n, th = 3.14159265f * t, e = .5f - .5f * std::cos (th);
                pts.push_back ({ a.x + dir * kTurnBulge * 2.f * std::sin (th), a.y + (c.y - a.y) * e, a.z + (c.z - a.z) * e });
            }
        };
        // Kubische Bezier p0 -> p3 (ohne Endpunkt), Kontrollpunkte p1 / p2
        auto cubic = [&] (P3 p0, P3 p1, P3 p2, P3 p3, int n)
        {
            for (int i = 0; i < n; ++i)
            {
                const float t = (float) i / n, u = 1.f - t, c0 = u * u * u, c1 = 3.f * u * u * t, c2 = 3.f * u * t * t, c3 = t * t * t;
                pts.push_back ({ c0 * p0.x + c1 * p1.x + c2 * p2.x + c3 * p3.x, c0 * p0.y + c1 * p1.y + c2 * p2.y + c3 * p3.y, c0 * p0.z + c1 * p1.z + c2 * p2.z + c3 * p3.z });
            }
        };

        const P3 S { -kFarReach, -kStartY, 0.f };          // Anfang: Betrachterebene, ganz oben links
        const P3 Apass { R, yA, zFar }, B0 { R, 0.f, 0.f }, B1 { L, 0.f, 0.f };
        const float dx = Apass.x - S.x;
        // Halbkreisfoermiger Bogen nach hinten: startet in die Tiefe, kommt bei "hinten rechts" waagrecht (+x) an = tangential zur Kehre R
        const P3 c1 { S.x + .25f * dx, S.y + .5f * (Apass.y - S.y), zFar };
        const P3 c2 { Apass.x - kStartCurve * dx, Apass.y, zFar };

        cubic (S, c1, c2, Apass, 260);                     // oben links (vorne) -> bogenfoermig nach hinten -> hinten rechts
        turn (Apass, B0, +1.f, 60);                        // Kehre R: hinten rechts -> vorne rechts (B0)
        const size_t nFirst = pts.size();
        b.iNow = nFirst + 80;                              // Mitte der Bahn B (160 Punkte)
        line (B0, B1, 160);

        // Zweite Haelfte: exaktes Spiegelbild der ersten (x -> -x, y so gespiegelt, dass es projiziert an der Mittellinie von B gespiegelt ist), rueckwaerts durchlaufen
        auto mirror = [&] (const P3& q) { return P3 { -q.x, -q.y + (yA + yC) * (q.z / std::max (1e-6f, zFar)), q.z }; };
        pts.push_back (B1);
        for (size_t i = nFirst; i-- > 0; )
            pts.push_back (mirror (pts[i]));
        return b;
    }

    // uEnd so waehlen, dass der Pfadpunkt u = uNow genau in der Mitte von Bahn B liegt (Jetzt in der Bildmitte).
    // Der zweite Bogen ist das exakte Spiegelbild des ersten (gleiche projizierte Laenge, siehe build), also ist die Gesamtlaenge = 2 * Laenge bis "Jetzt";
    // daraus folgt in geschlossener Form uEnd = 1 - 2 * (1 - uNow), bei uNow = .5 genau 0. Gilt fuer jede Flaeche und jeden Fluchtpunkt.
    static float uEndForNow (float uNow = .5f) { return 1.f - 2.f * (1.f - uNow); }

    // area: Flaeche der Darstellung (Mitte = Bildmitte der Vorderebene), vpY: Fluchtpunkt-Hoehe (wie Space::vpY(), < 0 = Mitte), bk: Tiefen-Massstab wie Space::BK.
    // Teuer (Punkte projizieren + Bogenlaenge): das Ergebnis nur bei Groessenaenderung neu bauen und zwischenspeichern.
    static PathFn make (Rect area, float uEnd, float vpY = -1.f, float bk = kDefaultBK, float ampFar = kDefaultAmpFar)
    {
        const float halfW = area.getWidth() * .5f * (1.f - kTurnBulge), cx = area.getCentreX();
        const float cB = area.getCentreY(), hy = std::max (1e-3f, area.getHeight() * .5f);
        const float vp = vpY < 0 ? cB : vpY, kz = 1.f / bk - 1.f;

        const float zFar = (1.f / kFarScale - 1.f) / kz;   // Tiefe, in der der Massstab kFarScale ist
        // Abstand der Durchgangspunkte A / C von der Mitte (Anteil der halben Hoehe): Band von B = 2 * ampFar * kMainHeight, Band hinten = kFarHeight davon -> Aussenkante bei kBandFit * Band(B)
        const float bandB = 2.f * ampFar * kMainHeight, backOffset = bandB * (kBandFit - kFarHeight);
        const auto built = build ((cB - vp) / hy, kFarScale, zFar, backOffset);
        const std::vector<P3> pts = built.pts;
        auto proj = [=] (const P3& q, float& s) { s = 1.f / (1.f + q.z * kz); return Vec (cx + q.x * halfW * s, vp + (cB + q.y * hy - vp) * s); };

        std::vector<float> cum (pts.size(), 0.f);   // projizierte Bogenlaenge (Bildschirmpixel) -> gleichmaessige Parametrierung auf dem Bildschirm
        { float s0 = 1.f, s1 = 1.f; auto prev = proj (pts[0], s0); for (size_t i = 1; i < pts.size(); ++i) { const auto q = proj (pts[i], s1); cum[i] = cum[i - 1] + prev.getDistanceFrom (q); prev = q; } }
        const float total = cum.back();

        const float endT = std::min (1.f, kEndTaper / std::max (1e-6f, 1.f - uEnd));   // kEndTaper in u -> in t umgerechnet (gleiche Spitzenlaenge an Anfang und Ende)
        return [=] (float u, Vec& p, float& s) -> bool
        {
            const float t = mp::jlimit (0.f, 1.f, (u - uEnd) / std::max (1e-6f, 1.f - uEnd));   // 0 = Anfang (tief hinten links, u = uEnd), 1 = Ende (tief hinten rechts, u = 1)
            const float d = t * total;
            size_t k = (size_t) (std::upper_bound (cum.begin(), cum.end(), d) - cum.begin()); k = mp::jlimit<size_t> (1, pts.size() - 1, k);
            const float f = (d - cum[k-1]) / std::max (1e-6f, cum[k] - cum[k-1]);
            const P3 a = pts[k-1], b = pts[k];
            const P3 q3 { a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f, a.z + (b.z - a.z) * f };
            p = proj (q3, s);
            // Hoehe unabhaengig von der Lage: Bahn B (z = 0) bekommt kMainHeight, bei z = zFar kFarHeight relativ dazu, weiter hinten laeuft sie gegen 0 (Klammer gegen negative Werte)
            s *= kMainHeight * std::max (0.f, 1.f + (kFarHeight / kFarScale - 1.f) * (q3.z / std::max (1e-6f, zFar)));
            if (t < endT) { const float q = t / endT; s *= q * q * (3.f - 2.f * q); }                   // Anfang laeuft aus einem Punkt heraus
            if (t > 1.f - endT) { const float q = (1.f - t) / endT; s *= q * q * (3.f - 2.f * q); }     // Ende laeuft in einem Punkt aus (frueher MasterScope::taper)
            return true;
        };
    }
};
}
