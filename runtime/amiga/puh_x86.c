/* puh.elf: the x86 half of "Puh der Baer", which takes Paula's place and
 * plays through AHI. By Bernd Meyer, 2001, from Martin Blom's NallePUH; from
 * the Amithlon CD (AMIthlon/Extras/puhderbaer). GNU General Public License,
 * version 2 or later.
 *
 * Changed for Amithlon NG, 2026-12-30: a channel's interrupt comes at once
 * when its DMA is switched on, as Paula's does (dma_on()). The original
 * raised it when AHI began to play the sound. audio.device starts a channel
 * at volume 0 and sets the volume in that interrupt, and a program that took
 * the interrupt over directly after the start (Quake III) had a silent
 * channel in about half of its starts.
 *
 * Link it with amiga/warp3d/elf.ld: Amithlon's loader gives a .bss no memory
 * of its own, and the original's queue of commands lay behind the object.
 */

/* called from 68k code */
#define ELFFUN __attribute__((regparm(3)))
/* Amithlon's memory is the 68k's, in its byte order, at the same addresses */
#define lpeek(a) __builtin_bswap32(*(a))
extern void write_log(const char *format, ...);
/* function, d0, d1, a0, a1, a6 */
extern unsigned int call68k(unsigned int, unsigned int, unsigned int, unsigned int, unsigned int, unsigned int);

unsigned int my_wget1(unsigned int addr);
void my_wput1(int hpos, unsigned int addr, unsigned int val);

typedef unsigned int wgetfun(unsigned int);
typedef void         wputfun(int, unsigned int, unsigned int);

wgetfun* orig_wget;
wputfun* orig_wput;

/* How to hook into Amithlon */
extern void* custom_wget_1_HOOK;
extern void* custom_wput_1_HOOK;
extern void INTREQ(unsigned short bits);

#define DMAF_AUDIO 0x000f
#define DMAF_AUD0 0x0001
#define DMAF_AUD1 0x0002
#define DMAF_AUD2 0x0004
#define DMAF_AUD3 0x0008
#define DMAF_MASTER 0x0200
#define DMAF_SETCLR 0x8000

#define INTF_AUD3 (1<<10)
#define INTF_AUD2 (1<<9)
#define INTF_AUD1 (1<<8)
#define INTF_AUD0 (1<<7)
#define INTF_AUDIO (INTF_AUD0 | INTF_AUD1 | INTF_AUD2 | INTF_AUD3)
#define INTF_SETCLR 0x8000
#define INTF_INTEN (1<<14)

#define DMACONR 0x002
#define ADKCONR 0x010
#define INTENAR 0x01c
#define INTREQR 0x01e
#define DMACON  0x096
#define INTENA  0x09a
#define INTREQW 0x09c
#define ADKCON  0x09e

#define AUD0LCH 0x0a0
#define AUD0LCL 0x0a2
#define AUD0LEN 0x0a4
#define AUD0PER 0x0a6
#define AUD0VOL 0x0a8
#define AUD0DAT 0x0aa

#define AUD1LCH 0x0b0
#define AUD1LCL 0x0b2
#define AUD1LEN 0x0b4
#define AUD1PER 0x0b6
#define AUD1VOL 0x0b8
#define AUD1DAT 0x0ba

#define AUD2LCH 0x0c0
#define AUD2LCL 0x0c2
#define AUD2LEN 0x0c4
#define AUD2PER 0x0c6
#define AUD2VOL 0x0c8
#define AUD2DAT 0x0ca

#define AUD3LCH 0x0d0
#define AUD3LCL 0x0d2
#define AUD3LEN 0x0d4
#define AUD3PER 0x0d6
#define AUD3VOL 0x0d8
#define AUD3DAT 0x0da

typedef struct x86_PUHData_t
{
  unsigned int                 m_DMACON;
  unsigned int                 m_INTREQ;
  unsigned int                 m_INTENA;

  char                         m_SoundOn[4];
  unsigned int                 m_SoundLength[4];
  unsigned int                 m_SoundLocation[4];
  int                          m_CausePending;
  /* AHI has yet to report the start of a sound whose interrupt was raised
     when the DMA was switched on */
  char                         m_Early[4];
} x86_puhdata;

#define PENDING 0 // I don't think we actually need this

#define TRUE  1
#define FALSE 0
x86_puhdata pd;

#define AHISF_IMM 1
#define AHISF_NONE 0

void wakeup_piglet(void);

typedef struct {
  int          cmd;
  int          channel;
  unsigned int where;
  unsigned int len;
  int          when;
  int          full;
} AHI_cmd;

#define reverse(x) x=lpeek((unsigned int *)&(x))
void swap(AHI_cmd* x)
{
  reverse(x->cmd);
  reverse(x->channel);
  reverse(x->where);
  reverse(x->len);
  reverse(x->when);
}

#define FIFOSIZE 1024

AHI_cmd fifo[FIFOSIZE];
int fifo_in=0;
int fifo_out=0;

#define AHI_CMD_NOSOUND  1
#define AHI_CMD_SETSOUND 2
#define AHI_CMD_SETVOL   3
#define AHI_CMD_SETFREQ  4

void add_fifo(int cmd, int channel, unsigned int where,
	      unsigned int len, int when)
{
  AHI_cmd* x=fifo+fifo_in;
  fifo_in=(fifo_in+1)%FIFOSIZE;

  x->cmd=cmd;
  x->channel=channel;
  x->where=where;
  x->len=len;
  x->when=when;
  x->full=1;
  wakeup_piglet();
}

void Proddle(int cause)
{
  int setbits=pd.m_INTREQ & pd.m_INTENA;

  (void)cause;

  // write_log("Proddle with setbits=%04x, cause %d\n",setbits,cause);
  INTREQ((setbits&0x7fff)|0x8000);
}


void AHI_NoSound(int channel, int when)
{
  // write_log("AHI_NoSound(%d,%d)\n",channel,when);
  add_fifo(AHI_CMD_NOSOUND,channel,0,0,when);
}

void AHI_SetSound(int channel, unsigned int where,
		  unsigned int length, int when)
{
  // write_log("AHI_SetSound(%d,0x%x,0x%x,%d)\n",channel,where,length,when);
  add_fifo(AHI_CMD_SETSOUND,channel,where,length,when);
}

void AHI_SetFreq(int channel, unsigned int value)
{
  // write_log("AHI_SetFreq(%d,%d)\n",channel,value);
  add_fifo(AHI_CMD_SETFREQ,channel,value,0,0);
}

void AHI_SetVol(int channel, unsigned int value)
{
  // write_log("AHI_SetVol(%d,%d)\n",channel,value);
  add_fifo(AHI_CMD_SETVOL,channel,value,0,0);
}

unsigned int my_wget1(unsigned int addr)
{
  int reg=addr&0x1fe;
  unsigned int result;

  switch(reg)
  {
    case DMACONR:
      result  = orig_wget(addr);
      result &= ~DMAF_AUDIO;
      result |= ( pd.m_DMACON & DMAF_AUDIO );
      break;

    case INTENAR:
      result  = orig_wget(addr);
      result &= ~INTF_AUDIO;
      result |= ( pd.m_INTENA & INTF_AUDIO );
      break;

    case INTREQR:
      result  = orig_wget(addr);
      result &= ~INTF_AUDIO;
      result |= ( pd.m_INTREQ & INTF_AUDIO );
      break;

    default:
      // Just carry out the intercepted read operation

      result = orig_wget(addr);
      break;
  }

  return result;
}

static void dma_on(int channel)
{
  pd.m_SoundOn[ channel ] = TRUE;

  if( pd.m_SoundLength[ channel ] == 2 )
  {
    // SoundTracker-style silence
    AHI_NoSound( channel, AHISF_IMM );
    return;
  }
  AHI_SetSound( channel, pd.m_SoundLocation[ channel ], pd.m_SoundLength[ channel ], AHISF_IMM );

  // Paula has taken the address and the length: the program may write the next
  pd.m_Early[ channel ] = TRUE;
  pd.m_INTREQ |= INTF_AUD0 << channel;
  if( pd.m_INTENA & pd.m_INTREQ & INTF_AUDIO )
    Proddle(8);
}

void my_wput1(int hpos, unsigned int addr, unsigned int val)
{
  int reg=addr&0x1fe;
  int value=(unsigned short)val;

  switch( reg )
  {
    case DMACON:
    {
      unsigned int old_dmacon;
      unsigned int new_dmacon;
      unsigned int xor_dmacon;

      if( pd.m_DMACON & DMAF_MASTER )
      {
        old_dmacon = pd.m_DMACON;
      }
      else
      {
        old_dmacon = 0;
      }

      if( value & DMAF_SETCLR )
      {
        pd.m_DMACON |= ( value & ~DMAF_SETCLR );
      }
      else
      {
        pd.m_DMACON &= ~( value & ~DMAF_SETCLR );
      }

      if( pd.m_DMACON & DMAF_MASTER )
      {
        new_dmacon = pd.m_DMACON;
      }
      else
      {
        new_dmacon = 0;
      }

      xor_dmacon = old_dmacon ^ new_dmacon;

      {
        int channel;

        for( channel = 0; channel < 4; channel++ )
        {
          if( ! ( xor_dmacon & ( DMAF_AUD0 << channel ) ) )
            continue;
          if( new_dmacon & ( DMAF_AUD0 << channel ) )
            dma_on( channel );
          else
          {
            pd.m_SoundOn[ channel ] = FALSE;
            pd.m_Early[ channel ]   = FALSE;
            AHI_NoSound( channel, AHISF_IMM );
          }
        }
      }

      // orig_wput(hpos,addr, value & ~DMAF_AUDIO ); // FIXME
      break;
    }

    case INTENA:
      if( value & INTF_SETCLR )
      {
        pd.m_INTENA |= ( value & ~INTF_SETCLR );
      }
      else
      {
        pd.m_INTENA &= ~( value & ~INTF_SETCLR );
      }

      orig_wput(hpos,addr, value /* & ~INTF_AUDIO */);

      if( ( pd.m_INTENA & pd.m_INTREQ & INTF_AUDIO ) &&
          ! pd.m_CausePending )
	{
	  pd.m_CausePending = PENDING;
	  Proddle(1);
	}
      break;


    case INTREQW:
      if( value & INTF_SETCLR )
      {
        pd.m_INTREQ |= ( value & ~INTF_SETCLR );
      }
      else
      {
        pd.m_INTREQ &= ~( value & ~INTF_SETCLR );
      }

      orig_wput(hpos, addr, value);

      if( ( pd.m_INTENA & pd.m_INTREQ & INTF_AUDIO ) &&
          ! pd.m_CausePending )
	{
	  pd.m_CausePending = PENDING;
	  Proddle(2);
	}
      break;


    case ADKCON:
      orig_wput(hpos,addr, value );
      break;

    case AUD0LCH:
    case AUD1LCH:
    case AUD2LCH:
    case AUD3LCH:
      pd.m_SoundLocation[ ( reg - AUD0LCH ) >> 4 ] &= 0x0000ffff;
      pd.m_SoundLocation[ ( reg - AUD0LCH ) >> 4 ] |= value << 16;
      break;

    case AUD0LCL:
    case AUD1LCL:
    case AUD2LCL:
    case AUD3LCL:
    {
      int channel     = ( reg - AUD0LCL ) >> 4;

      pd.m_SoundLocation[ channel ] &= 0xffff0000;
      pd.m_SoundLocation[ channel ] |= value;

      if( pd.m_SoundOn[ channel ] )
      {
        // Queue it
        if( pd.m_SoundLength[ channel ] == 2 )
        {
          // SoundTracker-style silece
          AHI_NoSound( channel,AHISF_NONE );
        }
        else
        {
          AHI_SetSound( channel,
                        pd.m_SoundLocation[ channel ],
                        pd.m_SoundLength[ channel ],
                        AHISF_NONE );
        }
      }
      break;
    }

    case AUD0LEN:
    case AUD1LEN:
    case AUD2LEN:
    case AUD3LEN:
    {
      int channel = ( reg - AUD0LEN ) >> 4;

      pd.m_SoundLength[ channel ] = value * 2;

      if( pd.m_SoundOn[ channel ] )
      {
        // Queue it
        if( pd.m_SoundLength[ channel ] == 2 )
        {
          // SoundTracker-style silece
          AHI_NoSound(channel,AHISF_NONE );
        }
        else
        {
          AHI_SetSound( channel,
                        pd.m_SoundLocation[ channel ],
                        pd.m_SoundLength[ channel ],
                        AHISF_NONE );
        }
      }
      break;
    }

    case AUD0PER:
    case AUD1PER:
    case AUD2PER:
    case AUD3PER:
    {
      int   channel = ( reg - AUD0PER ) >> 4;

      AHI_SetFreq( channel,
		   value);
      break;
    }

    case AUD0VOL:
      AHI_SetVol( 0,
                  value );
      break;

    case AUD1VOL:
      AHI_SetVol( 1,
                  value );
      break;

    case AUD2VOL:
      AHI_SetVol( 2,
                  value );
      break;

    case AUD3VOL:
      AHI_SetVol( 3,
                  value );
      break;

    case AUD0DAT:
      if( ( pd.m_DMACON & DMAF_AUD0 ) == 0 )
      {
        pd.m_INTREQ |= INTF_AUD0;

	if( ( pd.m_INTENA & INTF_AUD0 ) &&
	    ! pd.m_CausePending )
	  {
	    pd.m_CausePending = PENDING;
	    Proddle(3);
	  }
      }
      break;

    case AUD1DAT:
      if( ( pd.m_DMACON & DMAF_AUD1 ) == 0 )
      {
        pd.m_INTREQ |= INTF_AUD1;

	if( ( pd.m_INTENA & INTF_AUD1 ) &&
	    ! pd.m_CausePending )
	  {
	    pd.m_CausePending = PENDING;
	    Proddle(4);
	  }
      }
      break;

    case AUD2DAT:
      if( ( pd.m_DMACON & DMAF_AUD2 ) == 0 )
      {
        pd.m_INTREQ |= INTF_AUD2;

	if( ( pd.m_INTENA & INTF_AUD2 ) &&
	    ! pd.m_CausePending )
	  {
	    pd.m_CausePending = PENDING;
	    Proddle(5);
	  }
      }

      break;

    case AUD3DAT:
      if( ( pd.m_DMACON & DMAF_AUD3 ) == 0 )
      {
        pd.m_INTREQ |= INTF_AUD3;

	if( ( pd.m_INTENA & INTF_AUD3 ) &&
	    ! pd.m_CausePending )
	  {
	    pd.m_CausePending = PENDING;
	    Proddle(6);
	  }
      }

      break;

    default:
      // Just carry out the intercepted write operation

      orig_wput(hpos, addr, value );
      break;
  }
}


void init_puh(void) ELFFUN;
int exit_puh(void) ELFFUN;

void ELFFUN init_puh(void)
{
  write_log("init_puh called\n");

  orig_wget=custom_wget_1_HOOK;
  orig_wput=custom_wput_1_HOOK;

  custom_wput_1_HOOK=my_wput1;
  custom_wget_1_HOOK=my_wget1;

  pd.m_DMACON               = DMAF_MASTER;
  pd.m_INTENA               = INTF_INTEN;
  pd.m_CausePending         = 0;

  write_log("wget/wput are %p/%p\n",orig_wget,orig_wput);
}

int ELFFUN exit_puh(void)
{
  int answer=0;

  write_log("exit_puh called\n");

  if (custom_wget_1_HOOK==my_wget1)
    custom_wget_1_HOOK=orig_wget;
  else
    answer|=1;

  if (custom_wput_1_HOOK==my_wput1)
    custom_wput_1_HOOK=orig_wput;
  else
    answer|=2;

  return answer;
}

/* Some fun stuff from inside Amithlon */
typedef struct schneewitchen_t {
    unsigned int atask;
    int          asignal;
    unsigned int awaiting_wakeup;
    struct schneewitchen_t* next;
    struct schneewitchen_t** basesl;
    struct schneewitchen_t* nextsll;
} schneewitchen;

typedef schneewitchen* sleeplist;

extern unsigned int sleep_on_sleeplist(sleeplist* sl, unsigned int imask);
extern void wakeup_sleeplist(sleeplist* sl);

/* And now let's use it */

sleeplist piglet;


void puh_action(unsigned int imask, unsigned int pd, unsigned int h) ELFFUN;
void ELFFUN puh_action(unsigned int imask, unsigned int pd, unsigned int h)
{
  while (!(sleep_on_sleeplist(&piglet,imask)&imask)) {
    while (fifo[fifo_out].full) {
      AHI_cmd* x=fifo+fifo_out;

      x->full=0;
      fifo_out=(fifo_out+1)%FIFOSIZE;
      swap(x);
      call68k(h,pd,(unsigned int)x,fifo_out,0,0);
    }
  }
}

void wakeup_piglet(void)
{
  wakeup_sleeplist(&piglet);
}


void played_sound(int channel) ELFFUN;
void ELFFUN played_sound(int channel)
{
  if( pd.m_Early[ channel ] )
  {
    // its interrupt has been
    pd.m_Early[ channel ] = FALSE;
    return;
  }

  pd.m_INTREQ |= (1 << ( 7 + channel));

  if( pd.m_INTENA & pd.m_INTREQ & INTF_AUDIO )
  {
    pd.m_CausePending = PENDING;
    Proddle(7);
  }
}


