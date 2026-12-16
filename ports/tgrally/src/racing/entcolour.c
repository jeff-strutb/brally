/* entcolour.c -- car artwork records and their paint colours
 */
#include "tgr/common.h"
#include "tgr/car.h"

/* -- declarations -- */
#include "tgr/load.h"
void BrEntPaintTexture(BrCarModel *m, unsigned int r, unsigned int g, int b);
void BrCarPhysInit(BrCar *car);
void BrCarColourFromModel(BrCar *car, BrCarModel *m);
void BrCarModelInstall(int slot, int car);
void BrFatal(char *msg);
void BrEntSetRecord(BrCar *car, int slot);
void BrEntRefreshColour(BrCar *car);
extern int D_8031B238[];
extern unsigned char D_8028B904[][3];
void BrCarResetFrames(BrCar *car);
/* -- end declarations -- */

/* WHAT IT DOES: Repaint a car's artwork record in the car's own colour (its
 * red, green and blue reduced to the 5-bit texture format), then refresh
 * what depends on it.  Japan's cars keep their liveries: it only refreshes. */
/* @implements 0x80220398 tgr BrEntRefreshColour */
void BrEntRefreshColour(BrCar *car)
{
#if !TGR_REGION_JPN
  BrEntPaintTexture(car->model, car->colour[0] >> 3, car->colour[1] >> 3,
                    car->colour[2] >> 3);
#endif
  BrCarPhysInit(car);
}

/* WHAT IT DOES: Load a car into its slot and attach that car's artwork
 * record to the entity, repainting it.  In Japan the car instead takes its
 * colour from the record's livery. */
/* @implements 0x80220438 tgr BrEntLoadRecord */
void BrEntLoadRecord(BrCar *car, int slot, int kind)
{
  BrCarModelInstall(slot, kind);
  BrEntSetRecord(car, slot);
#if TGR_REGION_JPN
  BrCarColourFromModel(car, car->model);
#endif
}

#if TGR_REGION_JPN || TGR_REGION_EUR
/* WHAT IT DOES: Load a car into its slot, attach that car's artwork record
 * to the entity and paint it in the car's own colour (Japan only: the
 * paint-shop colour over the livery).  Europe has it without the paint,
 * and nothing in Europe calls it. */
/* @implements jpn:0x80220F38 tgr BrEntLoadRecordPainted */
/* @implements eur:0x80221774 tgr BrEntLoadRecordPainted */
void BrEntLoadRecordPainted(BrCar *car, int slot, int kind)
{
  BrCarModelInstall(slot, kind);
  BrEntSetRecord(car, slot);
#if TGR_REGION_JPN
  BrEntPaintTexture(car->model, car->colour[0] >> 3, car->colour[1] >> 3,
                    car->colour[2] >> 3);
#endif
}
#endif

/* WHAT IT DOES: Start car n's model into a slot, recording in the stream which
 * slot and car it is for.  The model is the pack's: it is in the slot at once
 * and the stream has nothing left to load (bufIdx named one of the 32 KB
 * stream buffers). */
/* @implements 0x80220474 tgr BrCarModelStream */
void BrCarModelStream(BrStream *s, int slot, int car, int bufIdx)
{
  memset(&s->u, 0, sizeof s->u);
  BrCarModelInstall(slot, car);
  s->slot = slot;
  s->car = car;
}

/* WHAT IT DOES: Tell whether an entity slot is unused (it has no owner
 * yet). */
/* @implements 0x80220534 tgr BrEntIsFree */
int BrEntIsFree(void *p)
{
  return ((BrStream *)p)->u.left == 0;
}

/* WHAT IT DOES: Attach one of the car artwork records to a car and repaint
 * it in its own colour. */
/* @implements 0x802203F0 tgr BrEntSetRecord */
void BrEntSetRecord(BrCar *car, int slot)
{
  car->model = &BrCarModels[slot].hdr;
  BrEntRefreshColour(car);
}

/* WHAT IT DOES: Finish a car's streamed load: the stream's model is in its
 * slot already (BrCarModelStream), so nothing is left (0). */
/* @implements 0x80220544 tgr BrEntLoadModel */
int BrEntLoadModel(BrStream *p)
{
  return p->u.left;
}


/* WHAT IT DOES: Give a car its slot's default body colour from the
 * three-byte colour table (0x8028B904) after resetting its model, and clear
 * the colour's fourth byte and two related fields. */
/* @implements 0x802260A0 tgr BrCarDefaultColour */
void BrCarDefaultColour(BrCar *car)
{
  unsigned char r;
  unsigned char g;
  unsigned char b;

  BrCarResetFrames(car);
  r = D_8028B904[car->slot][0];
  g = D_8028B904[car->slot][1];
  b = D_8028B904[car->slot][2];
  car->colour[3] = 0;
  car->x2068 = 0;
  car->xed8 = 0;
  car->colour[0] = r;
  car->colour[1] = g;
  car->colour[2] = b;
}

