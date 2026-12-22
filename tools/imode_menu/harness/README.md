# The i-mode drawing harness (PHASE2.md section 3, "Menu drawing" (2))

Runs the i-mode game's own drawing code from the jar (build 1.7.0, Gladiator's Hall; orig/imode/, read only) in a normal JVM and logs
each draw call. The DoJa classes the code needs are stubs (stubs/): `Graphics` writes every call to a log (F fillRect, L drawLine, I drawImage,
S drawString; colours AARRGGBB); the others are empty. The jar's classes load as they are (bytecode verification on).

- `BoxLog.java`: class j's window box, `a(Graphics, x, y, w, h)`, for rectangles on stdin ("x y w h", i-mode pixels). The image slots
  `j.a[]` are named icon_all / btl_system (j's loader: `r.a("icon_all.bmp", 0)`, `r.a("btl_system.bmp", 1)`).
- Used by `../check_box.py` (block `imode_look` of run_tests.sh), which compiles it into build/imode_harness (javac) when needed.

Add a driver here for the next routine to compare (the ATB bar, `c.b(Graphics)`; text drawing `j.a(String, x, y, flags)`).
