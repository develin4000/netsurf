/* Host side test for frontends/morphos/raster.c */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "morphos/raster.h"
static unsigned char px[100][100];
static void span(void *pw, int x0, int x1, int y){(void)pw;assert(x0>=0&&x1<=100&&y>=0&&y<100&&x0<x1);for(;x0<x1;x0++)px[y][x0]++;}
static int count(void){int n=0;for(int y=0;y<100;y++)for(int x=0;x<100;x++){assert(px[y][x]<=1);n+=px[y][x];}return n;}
static struct ns_clip all={0,0,100,100};
#define FILL(c) (memset(px,0,sizeof px),ns_poly_fill(&p,c,span,NULL))
int main(void){
 struct ns_poly p; ns_poly_init(&p);
 /* exact rectangle, both windings */
 ns_poly_point(&p,10,10);ns_poly_point(&p,30,10);ns_poly_point(&p,30,25);ns_poly_point(&p,10,25);ns_poly_end(&p);
 assert(FILL(&all)); assert(count()==300); assert(px[10][10]&&px[24][29]&&!px[25][10]&&!px[10][30]);
 struct ns_clip c={20,20,100,22}; assert(FILL(&c)); assert(count()==20);
 /* overlapping contour, nonzero: no double plotting; opposite winding: hole */
 ns_poly_point(&p,15,12);ns_poly_point(&p,15,20);ns_poly_point(&p,20,20);ns_poly_point(&p,20,12);ns_poly_end(&p);
 assert(FILL(&all)); assert(count()==300-40); ns_poly_fini(&p);
 /* circle partly outside the clip */
 ns_poly_arc(&p,50,50,20,0,360);ns_poly_end(&p); assert(FILL(&all)); assert(fabs(count()-M_PI*400)<25); ns_poly_fini(&p);
 ns_poly_arc(&p,0,0,40,0,360);ns_poly_end(&p); assert(FILL(&all)); assert(fabs(count()-M_PI*400)<25); ns_poly_fini(&p);
 /* angles go anticlockwise: 0..90 is the top right quadrant */
 ns_poly_point(&p,50,50);ns_poly_arc(&p,50,50,20,0,90);ns_poly_end(&p); assert(FILL(&all)); assert(px[42][58]&&!px[58][58]&&!px[42][42]); ns_poly_fini(&p);
 /* thick lines, bezier, degenerate and hostile input */
 ns_poly_segment(&p,10,50,60,50,4); assert(FILL(&all)); assert(count()==200); ns_poly_fini(&p);
 ns_poly_point(&p,0,0);ns_poly_bezier(&p,0,0,0,50,50,99,99,99);ns_poly_end(&p); assert(FILL(&all)); assert(count()>0); ns_poly_fini(&p);
 ns_poly_point(&p,NAN,5);ns_poly_point(&p,1e30f,NAN);ns_poly_point(&p,-1e30f,60);ns_poly_point(&p,5,1e30f);ns_poly_end(&p); assert(FILL(&all)); ns_poly_fini(&p);
 assert(FILL(&all)); assert(count()==0);
 /* scaling */
 uint32_t s[16],d[64]; for(int i=0;i<16;i++)s[i]=0xff000000u|i*0x010101u*10;
 assert(ns_scale_argb(s,4,4,4,4,4,0,0,4,4,d,4)); assert(!memcmp(s,d,sizeof s));
 assert(ns_scale_argb(s,4,4,4,8,8,0,0,8,8,d,8)); assert(d[0]==s[0]&&d[63]==s[15]&&d[2]==s[1]&&d[1]==s[0]);
 assert(ns_scale_argb(s,4,4,4,1,1,0,0,1,1,d,1)); assert(d[0]==(0xff000000u|75*0x010101u));
 /* a window equals the same part of the whole */
 uint32_t w[4]; assert(ns_scale_argb(s,4,4,4,8,8,0,0,8,8,d,8)); assert(ns_scale_argb(s,4,4,4,8,8,3,5,2,2,w,2)); assert(w[0]==d[5*8+3]&&w[3]==d[6*8+4]);
 /* transparent pixels do not bleed colour */
 uint32_t t[2]={0xffff0000u,0x0000ff00u}; assert(ns_scale_argb(t,2,1,2,1,1,0,0,1,1,d,1)); assert(d[0]==0x80ff0000u);
 /* transparency from drawings on white and black: opaque, clear, half, noise */
 uint32_t on_w[5]={0x00102030u,0x00ffffffu,0x00ff7f7fu,0x00000000u,0xff000000u},on_b[5]={0x00102030u,0,0x00800000u,0x00ffffffu,0xff000000u};
 ns_find_alpha(on_w,on_b,d,5); assert(d[0]==0xff102030u&&d[1]==0&&d[2]==0x80ff0000u&&d[3]==0xffffffffu&&d[4]==0xff000000u);
 puts("raster: all tests passed"); return 0; }
