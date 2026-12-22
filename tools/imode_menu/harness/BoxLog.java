// BoxLog -- runs the i-mode game's own window box routine (class j, method a(Graphics, x, y, w, h), build 1.7.0) on rectangles and prints
// every draw call it makes (tools/imode_menu/harness/README.md). Input: lines "x y w h" (i-mode pixels) on stdin; output: "box x y w h",
// then its calls (F fillRect, L drawLine, I drawImage; colours AARRGGBB), as the port's FFD_IMODE_BOX_LOG prints them (game/imode_window.h).
import com.nttdocomo.ui.Graphics;
import com.nttdocomo.ui.PalettedImage;
import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.lang.reflect.Field;
import java.lang.reflect.Method;

public class BoxLog {
    public static void main(String[] args) throws Exception {
        Class<?> j = Class.forName("j");
        for (Field f : j.getDeclaredFields())
            if (f.getType() == PalettedImage[].class) {  // the image slots (j.a[0] = icon_all.bmp: j's loader, r.a("icon_all.bmp", 0))
                f.setAccessible(true);
                PalettedImage[] slots = (PalettedImage[]) f.get(null);
                slots[0] = new PalettedImage("icon_all");
                if (slots.length > 1) slots[1] = new PalettedImage("btl_system");
            }
        Method box = j.getDeclaredMethod("a", Graphics.class, int.class, int.class, int.class, int.class);
        box.setAccessible(true);
        Graphics g = new Graphics();
        BufferedReader in = new BufferedReader(new InputStreamReader(System.in));
        StringBuilder out = new StringBuilder();
        for (String line; (line = in.readLine()) != null;) {
            String[] p = line.trim().split("\\s+");
            if (p.length != 4) continue;
            int x = Integer.parseInt(p[0]), y = Integer.parseInt(p[1]), w = Integer.parseInt(p[2]), h = Integer.parseInt(p[3]);
            Graphics.log.setLength(0);
            box.invoke(null, g, x, y, w, h);
            out.append(String.format("box %d %d %d %d%n", x, y, w, h)).append(Graphics.log);
        }
        System.out.print(out);
    }
}
