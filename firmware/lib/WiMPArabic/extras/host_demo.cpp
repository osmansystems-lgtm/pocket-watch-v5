// Host preview of the ArabicDemo layout (same calls as the sketch, drawn into a 240x320 image).
#include <cstdio>
#include <vector>
#include "../src/WiMPArabic.h"
#include "../src/fonts/WiMPAr_Sans16.h"
#include "../src/fonts/WiMPAr_Sans22.h"
#include "../src/fonts/WiMPAr_Bold22.h"
#include "../src/fonts/WiMPAr_Bold30.h"
using namespace wimp_ar;
struct Fake { int W=240,H=320; std::vector<uint16_t> px; Fake():px(240*320,0){}
  void drawPixel(int x,int y,uint16_t c){ if(x>=0&&y>=0&&x<W&&y<H) px[y*W+x]=c; }
  void fillRect(int x,int y,int w,int h,uint16_t c){ for(int j=0;j<h;j++)for(int i=0;i<w;i++)drawPixel(x+i,y+j,c);} };
static uint16_t C(uint8_t r,uint8_t g,uint8_t b){ return (uint16_t)(((r&0xF8)<<8)|((g&0xFC)<<3)|(b>>3)); }
static const Font* const TITLE_FONTS[] = { &WIMP_AR_BOLD30, &WIMP_AR_BOLD22, &WIMP_AR_SANS22, &WIMP_AR_SANS16 };
static const Font* const NAME_FONTS[]  = { &WIMP_AR_BOLD22, &WIMP_AR_SANS22, &WIMP_AR_SANS16 };
int main(){
  Fake tft; const uint16_t BG=C(16,20,28),CARD=C(28,36,48),FG=C(240,244,250),ON=C(61,220,132),MUTED=C(152,162,179);
  tft.fillRect(0,0,240,320,BG);
  drawTextFit(tft, TITLE_FONTS, 4, 4, 10, "محطة الضخ الرئيسية", FG, BG, ALIGN_CENTER, 232);
  const char* names[]={"مصباح_نهاري","مضخة عطلة"}; const char* states[]={"فعّال","متوقف"};
  for(int i=0;i<2;i++){ int x=6+i*118,y=60; tft.fillRect(x,y,110,70,CARD);
    drawTextFit(tft, NAME_FONTS, 3, x+4, y+10, names[i], FG, CARD, ALIGN_CENTER, 102);
    drawText(tft, WIMP_AR_SANS16, x+4, y+44, states[i], i==0?ON:MUTED, CARD, ALIGN_CENTER, 102); }
  drawText(tft, WIMP_AR_SANS22, 234,150,"العداد: 25 / 100",FG,BG,ALIGN_RIGHT);
  drawText(tft, WIMP_AR_SANS22, 234,184,"Q0.1 متوقف",FG,BG,ALIGN_RIGHT);
  drawText(tft, WIMP_AR_SANS22, 234,218,"الساعة 12:30",FG,BG,ALIGN_RIGHT);
  drawText(tft, WIMP_AR_SANS16, 234,256,"لا إله إلا الله",MUTED,BG,ALIGN_RIGHT);
  drawText(tft, WIMP_AR_SANS16, 6,290,"WiMP PLC",MUTED,BG,ALIGN_LEFT);
  FILE*fp=fopen("demo.ppm","wb"); fprintf(fp,"P6\n240 320\n255\n");
  for(uint16_t c:tft.px){unsigned char rgb[3]={(unsigned char)(((c>>11)&31)*255/31),(unsigned char)(((c>>5)&63)*255/63),(unsigned char)((c&31)*255/31)};fwrite(rgb,1,3,fp);} fclose(fp);
  printf("title w@B30=%d B22=%d S22=%d; name1 B22=%d S22=%d S16=%d; name2 B22=%d\n",
    textWidth(WIMP_AR_BOLD30,"محطة الضخ الرئيسية"),textWidth(WIMP_AR_BOLD22,"محطة الضخ الرئيسية"),textWidth(WIMP_AR_SANS22,"محطة الضخ الرئيسية"),
    textWidth(WIMP_AR_BOLD22,names[0]),textWidth(WIMP_AR_SANS22,names[0]),textWidth(WIMP_AR_SANS16,names[0]),textWidth(WIMP_AR_BOLD22,names[1]));
}
