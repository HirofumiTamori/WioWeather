#include <cstdint>
#include <cstdio>
#include <cmath>
#include <vector>
#include <algorithm>
#define PI 3.14159265f
struct TFT_eSPI {
  int W, H; std::vector<uint16_t> px;
  TFT_eSPI(int w,int h):W(w),H(h),px(w*h,0){}
  void pset(int x,int y,uint16_t c){ if(x>=0&&y>=0&&x<W&&y<H) px[y*W+x]=c; }
  void fillRect(int x,int y,int w,int h,uint16_t c){ for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++)pset(i,j,c); }
  void fillCircle(int x0,int y0,int r,uint16_t c){ for(int y=-r;y<=r;y++)for(int x=-r;x<=r;x++) if(x*x+y*y<=r*r+r) pset(x0+x,y0+y,c); }
  void drawCircle(int x0,int y0,int r,uint16_t c){ for(int y=-r;y<=r;y++)for(int x=-r;x<=r;x++){int d=x*x+y*y; if(d<=r*r+r && d>=(r-1)*(r-1)+(r-1)) pset(x0+x,y0+y,c);} }
  void fillRoundRect(int x,int y,int w,int h,int r,uint16_t c){ for(int j=y;j<y+h;j++)for(int i=x;i<x+w;i++){ int cx=std::clamp(i,x+r,x+w-1-r), cy=std::clamp(j,y+r,y+h-1-r); int dx=i-cx,dy=j-cy; if(dx*dx+dy*dy<=r*r+r) pset(i,j,c);} }
  void fillTriangle(int x0,int y0,int x1,int y1,int x2,int y2,uint16_t c){
    int minx=std::min({x0,x1,x2}),maxx=std::max({x0,x1,x2}),miny=std::min({y0,y1,y2}),maxy=std::max({y0,y1,y2});
    auto e=[](int ax,int ay,int bx,int by,int px,int py){return (long)(bx-ax)*(py-ay)-(long)(by-ay)*(px-ax);};
    for(int y=miny;y<=maxy;y++)for(int x=minx;x<=maxx;x++){ long a=e(x0,y0,x1,y1,x,y),b=e(x1,y1,x2,y2,x,y),d=e(x2,y2,x0,y0,x,y); if((a>=0&&b>=0&&d>=0)||(a<=0&&b<=0&&d<=0)) pset(x,y,c);} }
  void drawString(const char*,int,int,int){}
};
#include "WeatherIcons.h"
int main(){
  int codes[]={0,0,2,2,3,45,53,63,73,81,81,85,95};
  bool days[]={1,0,1,0,1,1,1,1,1,1,0,1,1};
  int n=13, cols=5, cw=110, ch=110;
  TFT_eSPI g(cols*cw,((n+cols-1)/cols)*ch);
  for(int i=0;i<n;i++){ int cx=(i%cols)*cw+cw/2, cy=(i/cols)*ch+ch/2; g.fillRect(cx-cw/2,cy-ch/2,cw,1,0x2104); g.fillRect(cx-cw/2,cy-ch/2,1,ch,0x2104); icons::draw(g,cx,cy,codes[i],days[i]); }
  FILE*f=fopen("out.ppm","wb"); fprintf(f,"P6 %d %d 255\n",g.W,g.H);
  for(auto p:g.px){ unsigned char rgb[3]={(unsigned char)((p>>11)<<3),(unsigned char)(((p>>5)&63)<<2),(unsigned char)((p&31)<<3)}; fwrite(rgb,1,3,f);} fclose(f);
}
