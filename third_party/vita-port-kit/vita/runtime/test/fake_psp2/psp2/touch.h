#ifndef FAKE_PSP2_TOUCH_H
#define FAKE_PSP2_TOUCH_H
#define SCE_TOUCH_MAX_REPORT 8
#define SCE_TOUCH_PORT_FRONT 0
#define SCE_TOUCH_PORT_BACK 1
#define SCE_TOUCH_SAMPLING_STATE_START 1
typedef struct { short minAaX, minAaY, maxAaX, maxAaY, minDispX, minDispY, maxDispX, maxDispY; unsigned char minForce, maxForce, reserved[30]; } SceTouchPanelInfo;
typedef struct { unsigned char id, force; short x, y; unsigned char reserved[8]; unsigned short info; } SceTouchReport;
typedef struct { unsigned long long timeStamp; unsigned int status, reportNum; SceTouchReport report[SCE_TOUCH_MAX_REPORT]; } SceTouchData;
int sceTouchGetPanelInfo(unsigned int port, SceTouchPanelInfo *info);
int sceTouchPeek(unsigned int port, SceTouchData *data, unsigned int n);
int sceTouchSetSamplingState(unsigned int port, int state);
#endif
