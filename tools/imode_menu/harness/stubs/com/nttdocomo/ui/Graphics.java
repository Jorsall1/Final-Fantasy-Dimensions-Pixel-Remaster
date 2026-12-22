// Stub of DoJa's Graphics for the draw-log harness (tools/imode_menu/harness/README.md): every draw call is one line on Graphics.log.
package com.nttdocomo.ui;

public class Graphics {
    public static StringBuilder log = new StringBuilder();
    private int color = 0xff000000;

    public static int getColorOfRGB(int r, int g, int b, int a) { return (a << 24) | (r << 16) | (g << 8) | b; }
    public static int getColorOfRGB(int r, int g, int b) { return getColorOfRGB(r, g, b, 255); }
    public void setColor(int c) { color = c; }
    private String col() { return String.format("%08X", color); }
    public void fillRect(int x, int y, int w, int h) { log.append(String.format("F %d %d %d %d %s%n", x, y, w, h, col())); }
    public void drawLine(int x0, int y0, int x1, int y1) { log.append(String.format("L %d %d %d %d %s%n", x0, y0, x1, y1, col())); }
    public void drawImage(Image img, int dx, int dy, int sx, int sy, int w, int h) {
        log.append(String.format("I %d %d %d %d %d %d %s%n", dx, dy, sx, sy, w, h, img == null ? "null" : img.name));
    }
    public void drawImage(Image img, int dx, int dy) { log.append(String.format("I %d %d %s%n", dx, dy, img == null ? "null" : img.name)); }
    public void drawString(String s, int x, int y) { log.append(String.format("S %d %d %s %s%n", x, y, col(), s)); }
}
