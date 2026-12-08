#ifndef AFKVIEW_H
#define AFKVIEW_H

// 1st-person AFK view (see afkview.c).
int AfkViewActive(void);
void DrawAfkView(HDC hdc);
void DrawTalkView(HDC hdc);

#endif
