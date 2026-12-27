#ifndef CG_CAMS_H
#define CG_CAMS_H
typedef struct { unsigned lines, n, skipped, outside; } CamStats;
extern CamStats g_cs;
/* похоже ли начало файла на базу Navitel (IDX,X,Y,TYPE,SPEED,DirType,Direction) */
int cams_is_navitel(const unsigned char *d, int n);
/* Navitel txt -> SpeedCam.bkm; число камер или -1 (текст ошибки в err) */
int cams_convert(const WCHAR *src, const WCHAR *dst, WCHAR *err, int errmax);
/* область: прямоугольники в миллионных долях градуса (x - долгота, y - широта); пусто - все камеры */
typedef struct { int x0, y0, x1, y1; } CamBox;
#define CAM_MAXBOX 320
extern CamBox g_cbox[CAM_MAXBOX];
extern int g_ncbox;
/* оставить в готовом SpeedCam.bkm только точки области; число камер или -1 */
int cams_filter_bkm(const WCHAR *src, const WCHAR *dst, WCHAR *err, int errmax);
#endif
