/* pad.h -- the per-controller pad record, four of them (D_8036A8E0): what a
 * controller's read became (menu buttons and driving bits), the steering,
 * the recording of a lap being made and the one being played back.  Each
 * car holds a pointer to its slot's record (BrCar.pad).
 */
#ifndef TGR_PAD_H
#define TGR_PAD_H

typedef struct BrPadRec {
    unsigned int pressed;       /* the game's buttons that went down this frame: the d-pad 1/2/4/8
                                   (right, down, left, up), A 0x10, B 0x20, C 0x100-0x800, L 0x1000,
                                   R 0x2000, START 0x4000, Z 0x8000; in a race also 0x10000
                                   accelerate, 0x20000 brake, 0x40000 handbrake, 0x80000 both,
                                   0x100000/0x200000 gear up/down, bits 24-27 the camera, 0x3F0000
                                   recorded */
    unsigned int held;          /* buttons already acted on */
    int repeat[4];              /* stick auto-repeat timers, one per direction */
    float axis[3];              /* the stick's x and y, and the steering, each -1..1 */
    signed char steer;          /* the steering, -128..127 */
    unsigned char layout;       /* the control layout, 0..4 (4 is a steering wheel); from the
                                   season (or the ghost's header) */
    char pad26[2];
    int absent;                 /* non-zero while no controller answers on this port */
    unsigned char *rec[2];      /* the lap being recorded, per player (NULL for none) */
    int recLen[2];              /* bytes recorded so far */
    int recMax[2];              /* room for: the recording stops there; set to what was
                                   recorded when the lap is kept */
    unsigned char *ghost;       /* the recording being played back, NULL for none */
    int ghostPos;               /* bytes played */
    int ghostLen;               /* bytes in it */
    unsigned short hist[128];   /* ring of button changes (the cheats) */
    unsigned int histPos;       /* its newest entry */
    int index;                  /* which of the four */
    TgrPad *cont;               /* its controller's read */
} BrPadRec;

extern BrPadRec D_8036A8E0[4];

void BrPadMapRead(BrPadRec *pad);
void BrPadEdges(BrPadRec *pad);
void BrPadInit(BrPadRec *pad);
void BrPadConsume(BrPadRec *pad, unsigned int bits);
void BrPadStickToButtons(BrPadRec *pad);
void BrPadStickRepeatPos(unsigned int *pressed, int *timer, float *axis, unsigned int bit);
void BrPadStickRepeatNeg(unsigned int *pressed, int *timer, float *axis, unsigned int bit);
void BrCheatInput(BrPadRec *pad);

#endif
