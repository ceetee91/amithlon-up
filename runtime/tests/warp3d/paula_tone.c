/* paula_tone SECONDS [CHANNELS [LENGTH]]: a tone of about 440 Hz through
 * audio.device, as games that know only the Amiga's own sound chip play it
 * (Quake 3's port does), then what audio.device answered. Without something
 * in Paula's place nothing is heard. CHANNELS is a mask of Paula's channels
 * (1 and 8 are on the left, 2 and 4 on the right), played at once; LENGTH
 * the bytes of the sample, a multiple of 32. */
#include <devices/audio.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <clib/alib_protos.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
	int secs = argc > 1 ? atoi(argv[1]) : 5;
	UBYTE mask = argc > 2 ? atoi(argv[2]) : 3;
	int length = argc > 3 ? atoi(argv[3]) : 32;
	struct MsgPort *port = CreateMsgPort();
	struct IOAudio *io = (struct IOAudio *)CreateIORequest(port, sizeof *io);
	struct IOAudio *play[4] = { 0 };
	BYTE *wave = AllocVec(length, MEMF_CHIP | MEMF_CLEAR);
	int i, err;

	setvbuf(stdout, NULL, _IONBF, 0);
	if (!port || !io || !wave)
		return 20;
	for (i = 0; i < length; i++)
		wave[i] = i & 16 ? -100 : 100;
	io->ioa_Request.io_Message.mn_Node.ln_Pri = 127;
	io->ioa_Data = &mask;
	io->ioa_Length = 1;
	err = OpenDevice("audio.device", 0, (struct IORequest *)io, 0);
	printf("paula_tone: channels %d, %d bytes: audio.device: %d\n", mask, length, err);
	if (err)
		return 20;
	for (i = 0; i < 4; i++) {
		if (!(mask & 1 << i))
			continue;
		play[i] = (struct IOAudio *)CreateIORequest(CreateMsgPort(), sizeof *io);
		play[i]->ioa_Request.io_Device = io->ioa_Request.io_Device;
		play[i]->ioa_Request.io_Unit = (struct Unit *)(1 << i);
		play[i]->ioa_AllocKey = io->ioa_AllocKey;
		play[i]->ioa_Request.io_Command = CMD_WRITE;
		play[i]->ioa_Request.io_Flags = ADIOF_PERVOL;
		play[i]->ioa_Data = (UBYTE *)wave;
		play[i]->ioa_Length = length;
		play[i]->ioa_Period = 252;	/* 3546895 / 252 / 32 = 440 Hz */
		play[i]->ioa_Volume = 64;
		play[i]->ioa_Cycles = 0;	/* until it is stopped */
	}
	for (i = 0; i < 4; i++)
		if (play[i])
			BeginIO((struct IORequest *)play[i]);
	Delay(50 * secs);
	for (i = 0; i < 4; i++) {
		if (!play[i])
			continue;
		if (CheckIO((struct IORequest *)play[i]))
			printf("paula_tone: channel %d stopped by itself, error %d\n", i, play[i]->ioa_Request.io_Error);
		else
			AbortIO((struct IORequest *)play[i]);
		WaitIO((struct IORequest *)play[i]);
	}
	CloseDevice((struct IORequest *)io);
	FreeVec(wave);
	return 0;
}
