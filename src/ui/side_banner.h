// the side banner: a picture down the screen's right edge, behind the texts of
// the menus, the results and the chapter screen
#ifndef UI_SIDE_BANNER_H
#define UI_SIDE_BANNER_H

// queue the banner, made of images image and image + 1. on a narrow display it
// is 1.25 times as wide, and a nonzero right moves it 60 pixels right
void side_banner_queue(int image, float alpha, short order, int right);
// side_banner_queue, but a wide back buffer narrows it to keep its shape
void side_banner_queue_wide(int image, float alpha, short order, int right);

#endif
