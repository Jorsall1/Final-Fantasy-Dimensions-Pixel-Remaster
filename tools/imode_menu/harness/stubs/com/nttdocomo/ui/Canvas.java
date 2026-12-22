package com.nttdocomo.ui;

public abstract class Canvas {
    public Canvas() {}
    public void paint(Graphics g) {}
    public void processEvent(int type, int param) {}
    public Graphics getGraphics() { return new Graphics(); }
    public void repaint() {}
}
