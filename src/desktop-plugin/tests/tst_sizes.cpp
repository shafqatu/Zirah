// Windows keep the sizes their apps allow, and Arrange makes room beside its
// neighbours for a window that can't be as small as its part (../sizes.hpp).
// make tests APP=sizes
#include "sizes.hpp"

#include <QtTest>

using namespace zirah_sizes;

namespace QTest
{
template<> char *toString(const box_t& b)
{
    return qstrdup(QStringLiteral("%1,%2 %3×%4").arg(b.x).arg(b.y).arg(b.width).arg(b.height).toUtf8().constData());
}
}

class TestSizes : public QObject {
    Q_OBJECT
    // 1440 × 900 at 150 %: 960 × 600 points, 32 for the top bar
    static constexpr box_t area150{0, 32, 960, 568};
    static constexpr box_t area100{0, 32, 1440, 868};
    static limits_t least(int w, int h) { return with_frame(w, h, 0, 0, 0, 0); }
private slots:
    void limitsWithTheFrame()
    {
        // A frame Zirah draws: 2 × 7 across, 7 + 32 + 7 down
        const limits_t l = with_frame(450, 300, 0, 0, 14, 46);
        QCOMPARE(l.min_width, 464);
        QCOMPARE(l.min_height, 346);
        QCOMPARE(l.max_width, 0);              // none stays none
        QCOMPARE(within(100, 464, 0), 464);
        QCOMPARE(within(2000, 0, 900), 900);
        QCOMPARE(within(600, 0, 0), 600);
        // An app whose most is below its least: the least
        QCOMPARE(within(100, 500, 400), 500);
        QCOMPARE(within(800, 500, 400), 800);
    }

    // Super+right-drag and the edges (d-03, d-05 in out/fixes-0913-qemu)
    void dragsStopAtTheLeast()
    {
        // Control Panel (760 × 480) dragged by its bottom right to 200 × 290: it stops at its least
        const box_t cp{170, 60, 1100, 700};
        QCOMPARE(clamp({170, 60, 200, 290}, least(760, 480), LEFT | TOP, 0), (box_t{170, 60, 760, 480}));
        // Notes (420 × 280) by its left edge to 124 wide: its right edge stays, it doesn't slide
        QCOMPARE(clamp({1006, 40, 124, 300}, least(420, 280), RIGHT | TOP, 0), (box_t{710, 40, 420, 300}));
        // By its top left: both edges that move stop
        QCOMPARE(clamp({900, 500, 100, 100}, least(420, 280), RIGHT | BOTTOM, 0), (box_t{580, 320, 420, 280}));
        // Above its least nothing changes
        QCOMPARE(clamp(cp, least(760, 480), LEFT | TOP, 0), cp);
        // No least, no most: as asked
        QCOMPARE(clamp({0, 0, 10, 10}, limits_t{}, LEFT | TOP, 0), (box_t{0, 0, 10, 10}));
        // A box of no size is the app's to pick
        QCOMPARE(clamp({100, 100, 0, 0}, least(420, 280), LEFT | TOP, 0), (box_t{100, 100, 0, 0}));
    }

    void dragsStopAtTheMost()
    {
        const limits_t l = with_frame(300, 200, 640, 480, 0, 0);
        QCOMPARE(clamp({100, 100, 1200, 300}, l, LEFT | TOP, 0), (box_t{100, 100, 640, 300}));
        QCOMPARE(clamp({0, 100, 1200, 300}, l, RIGHT | TOP, 0), (box_t{560, 100, 640, 300}));
        // A window of one size (least = most): dragging its left edge moves nothing
        const limits_t fixed = with_frame(960, 680, 960, 680, 0, 0);
        QCOMPARE(clamp({300, 100, 900, 680}, fixed, RIGHT | TOP, 0), (box_t{240, 100, 960, 680}));
    }

    // A Windows program that may be resized says no least (Wine's Wayland driver):
    // it gets 320 × 200, and no other app does
    void windowsProgramsHaveAFloor()
    {
        const auto least = [](const char *app, int w, int h, int maxw = 0, int maxh = 0) {
            least_for(app, w, h, maxw, maxh);
            return box_t{0, 0, w, h};
        };
        const char *notepad = "zirah.windows.notepad-plus-plus-3f9a.notepad++.exe";
        QCOMPARE(least(notepad, 0, 0), (box_t{0, 0, 320, 200}));
        QCOMPARE(least("zirah.windows.once-1a2b.setup.exe", 0, 0), (box_t{0, 0, 320, 200}));
        // Not more than a most it says
        QCOMPARE(least(notepad, 0, 0, 280, 0), (box_t{0, 0, 280, 200}));
        QCOMPARE(least(notepad, 0, 0, 0, 150), (box_t{0, 0, 320, 150}));
        // Its own least (a window of one size says least = most) stays
        QCOMPARE(least(notepad, 180, 90, 180, 90), (box_t{0, 0, 180, 90}));
        QCOMPARE(least(notepad, 100, 0), (box_t{0, 0, 100, 0}));
        // Every other app as it says, none included; a lookalike isn't one
        QCOMPARE(least("org.zirah.notes", 0, 0), (box_t{0, 0, 0, 0}));
        QCOMPARE(least("notepad.exe", 0, 0), (box_t{0, 0, 0, 0}));
        QCOMPARE(least("zirah.windowsfoo", 0, 0), (box_t{0, 0, 0, 0}));
        QCOMPARE(least("", 0, 0), (box_t{0, 0, 0, 0}));
        // Dragged by its bottom right down to a strip, with Zirah's frame: it stops there
        int w = 0, h = 0;
        least_for(notepad, w, h, 0, 0);
        const limits_t l = with_frame(w, h, 0, 0, 14, 46);
        QCOMPARE(clamp({200, 100, 60, 30}, l, LEFT | TOP, 0), (box_t{200, 100, 334, 246}));
    }

    // Snapped: from the screen edge it's against, toward the middle, on the screen
    void snappedGrowsInward()
    {
        // Ludo (980 × 700) in the left half of 1440 × 900: it keeps the left edge
        QCOMPARE(clamp({0, 32, 720, 868}, least(980, 700), LEFT | TOP, TOP | BOTTOM | LEFT, area100),
                 (box_t{0, 32, 980, 868}));
        // In the right half: it grows to the left, off nothing
        QCOMPARE(clamp({720, 32, 720, 868}, least(980, 700), LEFT | TOP, TOP | BOTTOM | RIGHT, area100),
                 (box_t{460, 32, 980, 868}));
        // Whatever the gravity says (a drag's left behind)
        QCOMPARE(clamp({720, 32, 720, 868}, least(980, 700), RIGHT | BOTTOM, TOP | BOTTOM | RIGHT, area100),
                 (box_t{460, 32, 980, 868}));
        // A bottom quarter that must be taller grows up
        QCOMPARE(clamp({0, 466, 720, 434}, least(420, 500), LEFT | TOP, BOTTOM | LEFT, area100),
                 (box_t{0, 400, 720, 500}));
        // A middle third grows right, and stays on the screen
        QCOMPARE(clamp({480, 32, 480, 868}, least(500, 300), LEFT | TOP, TOP | BOTTOM, area100),
                 (box_t{480, 32, 500, 868}));
        QCOMPARE(clamp({1000, 32, 400, 868}, least(500, 300), LEFT | TOP, TOP | BOTTOM, area100),
                 (box_t{940, 32, 500, 868}));
    }

    void maximizedBiggerThanTheScreen()
    {
        // Ludo maximized at 150 %: it can't be smaller, so its top left stays on the screen
        QCOMPARE(clamp(area150, least(980, 700), LEFT | TOP, ALL, area150), (box_t{0, 32, 980, 700}));
        // A window of one size maximized: in the middle of the screen
        const limits_t fixed = with_frame(960, 680, 960, 680, 0, 0);
        QCOMPARE(clamp(area100, fixed, LEFT | TOP, ALL, area100), (box_t{240, 126, 960, 680}));
        // On the desktop beside (one screen to the right)
        const box_t next{1440, 32, 1440, 868};
        QCOMPARE(clamp(next, least(1600, 300), LEFT | TOP, ALL, next), (box_t{1440, 32, 1600, 868}));
    }

    // Arrange's rule (docs/design.md): the line between neighbours moves
    void theNeighbourReachesIn()
    {
        // c-34: Firefox (500 at 150 %) took 20 of the right half; Notes there gets the rest
        const box_t firefox{0, 32, 500, 568};
        const room_t r = make_room({480, 32, 480, 568}, least(420, 280), {{firefox, least(500, 300)}}, area150);
        QCOMPARE(r.box, (box_t{500, 32, 460, 568}));
        QCOMPARE(r.others.at(0), firefox);
    }

    void theNeighbourGivesWay()
    {
        // Notes (420) in the left half first, then Firefox (500) in the right: Notes gives 20
        const room_t r = make_room({480, 32, 480, 568}, least(500, 300), {{{0, 32, 480, 568}, least(420, 280)}}, area150);
        QCOMPARE(r.box, (box_t{460, 32, 500, 568}));
        QCOMPARE(r.others.at(0), (box_t{0, 32, 460, 568}));
        // Never below the card's smallest part (460), even when its app allows less
        const room_t r2 = make_room({480, 32, 480, 568}, least(540, 300), {{{0, 32, 480, 568}, least(300, 200)}}, area150);
        QCOMPARE(r2.others.at(0), (box_t{0, 32, 460, 568}));
        QCOMPARE(r2.box, (box_t{460, 32, 500, 568}));
        // ... and what's still missing, clamp() adds over the neighbour's edge (540 + 460 > 960)
        QCOMPARE(clamp(r2.box, least(540, 300), LEFT | TOP, TOP | BOTTOM | RIGHT, area150), (box_t{420, 32, 540, 568}));
        // One that may not be resized doesn't give way
        const room_t r3 = make_room({480, 32, 480, 568}, least(500, 300), {{{0, 32, 480, 568}, least(420, 280), false}}, area150);
        QCOMPARE(r3.box, (box_t{480, 32, 480, 568}));
        QCOMPARE(r3.others.at(0), (box_t{0, 32, 480, 568}));
    }

    void bothNeighboursOfAMiddleThird()
    {
        // 1920 wide: left and right thirds at 640; the middle one needs 800, from both sides
        const box_t wide{0, 32, 1920, 1048};
        const std::vector<other_t> sides{{{0, 32, 640, 1048}, least(400, 300)}, {{1280, 32, 640, 1048}, least(600, 300)}};
        const room_t r = make_room({640, 32, 640, 1048}, least(800, 300), sides, wide);
        // The part's middle is the screen's: the right one first, down to its least (40), then the left (120)
        QCOMPARE(r.others.at(1), (box_t{1320, 32, 600, 1048}));
        QCOMPARE(r.others.at(0), (box_t{0, 32, 520, 1048}));
        QCOMPARE(r.box, (box_t{520, 32, 800, 1048}));
        // On 1440 the left one stops at the card's smallest part (460), so 50 are still missing
        const std::vector<other_t> narrow{{{0, 32, 480, 868}, least(400, 300)}, {{960, 32, 480, 868}, least(470, 300)}};
        const room_t r2 = make_room({480, 32, 480, 868}, least(560, 300), narrow, area100);
        QCOMPARE(r2.others.at(1), (box_t{970, 32, 470, 868}));
        QCOMPARE(r2.others.at(0), (box_t{0, 32, 460, 868}));
        QCOMPARE(r2.box, (box_t{460, 32, 510, 868}));
    }

    void quartersGiveWayTogether()
    {
        // The left half beside the two right quarters: both move their left edge, by what the narrower allows
        const std::vector<other_t> right{{{720, 32, 720, 434}, least(600, 300)}, {{720, 466, 720, 434}, least(680, 300)}};
        const room_t r = make_room({0, 32, 720, 868}, least(780, 300), right, area100);
        QCOMPARE(r.box, (box_t{0, 32, 760, 868}));
        QCOMPARE(r.others.at(0), (box_t{760, 32, 680, 434}));
        QCOMPARE(r.others.at(1), (box_t{760, 466, 680, 434}));
        // The quarter below the top left one isn't beside it: untouched
        const std::vector<other_t> below{{{0, 466, 720, 434}, least(400, 300)}};
        QCOMPARE(make_room({0, 32, 720, 434}, least(900, 300), below, area100).others.at(0), (box_t{0, 466, 720, 434}));
    }

    void stackedShareTheHeight()
    {
        // An upright screen (1080 × 1920 at 150 %: 720 × 1280, 32 for the bar), top and bottom halves
        const box_t upright{0, 32, 720, 1248};
        const room_t r = make_room({0, 656, 720, 624}, least(400, 700), {{{0, 32, 720, 624}, least(400, 300)}}, upright);
        QCOMPARE(r.box, (box_t{0, 580, 720, 700}));
        QCOMPARE(r.others.at(0), (box_t{0, 32, 720, 548}));
    }

    void aWindowInThePartIsCovered()
    {
        // One lying in the part (snapped there before) isn't a neighbour: the window goes over it
        const box_t there{0, 32, 720, 868};
        const room_t r = make_room({0, 32, 720, 868}, least(420, 280), {{there, least(420, 280)}}, area100);
        QCOMPARE(r.box, (box_t{0, 32, 720, 868}));
        QCOMPARE(r.others.at(0), there);
        // Nobody beside, enough room: the part as it is
        QCOMPARE(make_room({720, 32, 720, 868}, least(420, 280), {}, area100).box, (box_t{720, 32, 720, 868}));
    }

    void aGapFillsFirst()
    {
        // A neighbour 20 away (a scale change put it there): the window takes the gap and touches it
        const room_t r = make_room({0, 32, 480, 568}, least(500, 300), {{{500, 32, 460, 568}, least(420, 280)}}, area150);
        QCOMPARE(r.box, (box_t{0, 32, 500, 568}));
        QCOMPARE(r.others.at(0), (box_t{500, 32, 460, 568}));
    }
};

QTEST_GUILESS_MAIN(TestSizes)
#include "tst_sizes.moc"
