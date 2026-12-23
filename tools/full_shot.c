// full_shot.c -- test shim (block screen_shape): the whole drawing surface (the bars too, which the game's own screenshot leaves out) of picture SHOT_AT as a PPM to SHOT_TO.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <SDL2/SDL.h>
#include <GL/gl.h>
void SDL_GL_SwapWindow(SDL_Window *w){static void(*real)(SDL_Window*);static long n;if(!real)real=dlsym(RTLD_NEXT,"SDL_GL_SwapWindow");
 const char*at=getenv("SHOT_AT"),*to=getenv("SHOT_TO");if(at&&++n==atol(at)){int W,H;SDL_GL_GetDrawableSize(w,&W,&H);unsigned char*p=malloc(W*H*3);glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,p);FILE*f=fopen(to,"wb");fprintf(f,"P6 %d %d 255\n",W,H);for(int y=H-1;y>=0;y--)fwrite(p+y*W*3,1,W*3,f);fclose(f);free(p);}real(w);}
