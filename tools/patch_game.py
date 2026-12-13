"""Fixes for bugs in the original game, made in the copy we translate (work/lift/C4l.exe, or the file named; original/ stays as it is).
Run before run_lift.py. Each one names its address, the bytes it expects and the new ones, and does nothing if it was made already."""
import os
import sys
import pefile
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); P = sys.argv[1] if len(sys.argv) > 1 else f'{R}/work/lift/C4l.exe'
PATCHES = [
    # Letter textures: a page holds n letters, but the loop leaves only once more than n are drawn, so a full page
    # gets one too many and that letter falls off the edge (the "w" of "Start New Game" at 3456x2234). ja -> jae
    (0x641EFF, '0f87b1fdffff', '0f83b1fdffff'),
    # Speed, the same result: an effect's technique lookup by key (0x5C55E0) keeps found techniques in a map, but not a
    # failed search (-1), so an effect without the first technique asked for searches all its techniques again in every
    # run of the draw list: 2.5% of a paused Roma et Nero frame. Keep -1 too. Each key goes with a fixed requirement list
    # (members of the technique and shadow managers; the other list is a fixed empty one), so a search that failed would
    # fail again. je -> nop nop
    (0x5C562D, '740f', '9090'),
    # People leaving the city walk to the map edge (TGoalPathToMapEdge, made by TGoalEmmigrate). When its route search
    # has found the path, slot 17 (0x743BB0) copies nothing more from it: the path is already in the goal's own +0x64,
    # and the follow-path goal it adds walks that. But the search, with every tile it looked at (48 bytes each), stays
    # at +0x10 for the whole walk, until Terminate deletes it. Slot 17 now deletes it after adding the subgoal, as
    # Terminate (0x888D60) does, and clears +0x10, which every later use checks. The room comes from leaving out its
    # exception frame, which only freed the new goal if its constructor threw.
    (0x743BB0, '6aff689841910064a100000000506489250000000083ec0856576a488bf1e81944f6ff8bf883c404897c240885ffc74424180000000074228d466450518b4e1485c98bc489642414890874068b118b02ffd057e8984d0200eb0233c08bc88bd6c7442418ffffffffe8b38803008b4c24105f64890d000000005e83c414c3cccc',
               '56578bf16a48e83144f6ff83c4048bf885ff741b8d466450518b4e14890c2485c974048b11ff1257e8c34d0200eb0233c08bc88bd6e8e68803008b4e1085c9740d8b016a01ff10c74610000000005f5ec3cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc'),
    # The search itself (TMapEdgePathFinder) looks for a way to any tile on the map's border: its estimate (0x6EEBD0)
    # is the distance to the nearest border, and at the start (0x6EECE0) it allows paths up to 1.25 times that plus 20.
    # In Roma et Nero (512 x 512) most of the border can't be walked, and some districts reach no open stretch: a search
    # walks up to a closed border, then fills everything within its length limit, tens of thousands of tiles, before it
    # finds an open stretch or fails. Each step is short too: 0x6F03E0 gives a search IterationsPerTick (100) only if the
    # last frame took under Physics/RunningWellMsThreshold (30 ms), else EarlyIterationsPerTick (25), and Roma et Nero at
    # Fast draws 2 frames a second. So searches lived for minutes, people started them faster than they ended, and at
    # Fast the game ran out of memory after about 36 minutes. Activate (0x743EA0) now gives the map-edge search it makes
    # 100 iterations a step whatever the frame time; the room comes from clearing the three fields with eax, which is
    # set again before it is read (xmm0 is not read after this).
    (0x743FEE, '0f57c0c7063c1da700f30f1186c8000000f30f1186cc000000c786d400000000000000',
               '31c0c7063c1da7008986c80000008986cc0000008986d4000000c74664640000009090'),
    # The map-edge search's own step check (slot 4, 0x6EEC80) now gives up after 5,000 iterations, about 7,000 tiles
    # (0.3 MB) in 50 steps, as the shared one (0x6F0250) gives up after Pathing/Distributed/Limits/MaxIterations
    # (2,000,000): at the end of a step (5), once the total at +0x6C has reached 5,000, it returns 0. Only this class
    # uses this slot. With 20,000 the searches alive at once still grew past 110 MB. Searches seen to find the edge
    # looked at 29 to 26,580 tiles. Room: the node copy uses movups for its first 16 bytes.
    (0x6EEC80, '8b44240856578b7c240c50578bf1e8bd15000083f803743a8b0f898ec80000008b57048996cc0000008b4f08898ed00000008b570c8996d4'
               '0000008b4f10898ed80000008b57145f8996dc0000005ec208005fb8030000005ec20800cccccccc',
               '8b44240856578b7c240c50578bf1e8bd15000083f803742c83f805750b817e6c88130000720231c00f10070f1186c80000008b4f10898ed8'
               '0000008b4f14898edc0000005f5ec20800cccccccccccccccccccccccccccccccccccccccccccccc'),
    # A person whose walk to the edge fails now leaves anyway. A walk searches up to three times before it fails.
    # TGoalEmmigrate's Process (0x73B750) removed the person (unit slot 0xB8/4) only when the walk ended (0); a failure
    # (1) went to the brain, which drops the goal, gives the person something else to do and keeps them in the city.
    # test eax, eax; jne -> cmp al, 2; je: only "still walking" (2) waits. The removal pushes its own 0 and returns 0.
    (0x73B780, '85c00f8582000000', '3c020f8482000000'),
]
pe = pefile.PE(P, fast_load=True); d = bytearray(open(P, 'rb').read()); n = 0
for va, old, new in PATCHES:
    o = pe.get_offset_from_rva(va - pe.OPTIONAL_HEADER.ImageBase); old, new = bytes.fromhex(old), bytes.fromhex(new); have = bytes(d[o:o + len(old)])
    if have == new: continue
    assert have == old and len(old) == len(new), f'{va:08X}: found {have.hex()}'
    d[o:o + len(new)] = new; n += 1
if n: open(P, 'wb').write(d)
print(n, 'patches made,', len(PATCHES) - n, 'already there')
