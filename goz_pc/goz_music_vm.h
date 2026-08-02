/*
 * goz_music_vm.inc -- music pattern VM (guest $3B36 / $3BF4).
 * FUN_3b36 call sites fixed vs asm (Ghidra mis-bound A/X/Y on
 * JSR $36E4 / $372F). FUN_3bf4 note-path 16-bit SBC + $3FF1/$3FF2
 * update rewritten from asm ($3C96..$3CFF) -- Ghidra borrow was wrong
 * and left $3FFC=$FF so the $3FF1 restore (aliases stream $4093 when
 * DAT_40ab=$A2) was skipped.
 * Included from goz.c. Not a separate vcxproj TU.
 */
#ifndef GOZ_MUSIC_VM_INC
#define GOZ_MUSIC_VM_INC

static void FUN_3bf4(byte param_1);


/*
 * FUN_3b36 - music IRQ tick. Guest $3B36.
 * Decomp in level1_memory.c is wrong on voice claim / mute X; this follows asm.
 */
// FUN_3b36
void goz_music_tick(void)
{
	byte x;
	byte y;
	byte slot;
	byte vol;
	byte alo;
	byte ahi;
	byte pri;
	byte c;

	if(DAT_39b4 != 0)
		return;
	DAT_39b4 = 1;

	x = 3;
	do {
		if((&DAT_3f34)[x] != 0) {
			c = (byte)((&DAT_3f75)[x] + 1);
			(&DAT_3f75)[x] = c;
			if(c == 0)
				(&DAT_3f79)[x] = (byte)((&DAT_3f79)[x] + 1);
			if(((&DAT_3f75)[x] == (&DAT_3f7d)[x]) &&
				((&DAT_3f79)[x] == (&DAT_3f81)[x])) {
				FUN_3bf4(x);
				(&DAT_3f75)[x] = 0;
				(&DAT_3f79)[x] = 0;
				y = (&DAT_40ab)[x];
				slot = (&DAT_3f38)[x];
				if((&DAT_3fd3)[y] == (&DAT_39b9)[slot])
					FUN_372f(slot);
			} else {
				y = (&DAT_40ab)[x];
				if((byte)(&DAT_3ffc)[y] <= (&DAT_3f79)[x] &&
					((&DAT_3f79)[x] != (&DAT_3ffc)[y] ||
					 (byte)(&DAT_3ffb)[y] <= (&DAT_3f75)[x])) {
					slot = (&DAT_3f38)[x];
					if((&DAT_3fd3)[y] == (&DAT_39b9)[slot]) {
						vol = (&DAT_39da)[slot];
						if(vol == 0)
							FUN_372f(slot);
						else if(vol == (&DAT_4004)[y]) {
							if((&DAT_4003)[y] <= (&DAT_39d6)[slot])
								FUN_372f(slot);
						} else if((&DAT_4004)[y] <= vol) {
							FUN_372f(slot);
						}
					}
				}
			}
		}
		if((char)x <= 0)
			break;
		x = (byte)(x - 1);
	} while(1);

	x = 3;
	do {
		c = (&DAT_3f8b)[x];
		(&DAT_3f8b)[x] = (byte)(c << 1);
		if((char)c < 0) {
			y = (&DAT_40ab)[x];
			pri = (&DAT_3fd3)[y];
			{
				ushort sum = (ushort)(y + 0xd5);
				alo = (byte)sum;
				ahi = (byte)(0x3f + (byte)(sum >> 8));
			}
			slot = audio_voice(alo, ahi, pri);
			(&DAT_3f38)[x] = slot;
		}
		if((char)x <= 0)
			break;
		x = (byte)(x - 1);
	} while(1);

	goz_audio_tick();
	DAT_39b4 = 0;
}


static void FUN_3bf4(byte param_1)

{
  ushort DAT_00fa;
  ushort DAT_00fc;
  ushort DAT_00fe;
  char cVar1;
  byte bVar2;
  undefined1 uVar4;
  byte bVar5;
  byte bVar6;
  undefined1 uVar7;
  bool bVar8;
  byte bStack0000;
  
  DAT_00fe = (ushort)(g_ram[0xfe] | ((ushort)g_ram[0xff] << 8));
  cVar1 = (&DAT_3f41)[param_1];
  (&DAT_3f41)[param_1] = cVar1 << 1;
  if (cVar1 < '\0') {
    bVar6 = (&DAT_40ab)[param_1];
    (&DAT_3fe7)[bVar6] = (&DAT_3f45)[param_1];
    (&DAT_3fe8)[bVar6] = (&DAT_3f49)[param_1];
    (&DAT_3ff1)[bVar6] = (&DAT_3f4d)[param_1];
    (&DAT_3ff2)[bVar6] = (&DAT_3f51)[param_1];
  }
  DAT_3f94 = '\0';
  DAT_3f93 = '\0';
  DAT_3f95 = 0;
  if (((&DAT_3fd3)[(byte)(&DAT_40ab)[param_1]] == '\0') &&
     (cVar1 = (&DAT_3f8f)[param_1], cVar1 != '\0')) {
    (&DAT_3fd3)[(byte)(&DAT_40ab)[param_1]] = cVar1;
    bStack0000 = param_1;
    FUN_371f(cVar1);
    (&DAT_3f8f)[bStack0000] = 0;
    param_1 = bStack0000;
  }
  do {
    while( true ) {
      uVar4 = (&DAT_3f6d)[param_1];
      DAT_00f8 = GUEST_PTR(CONCAT11((&DAT_3f71)[param_1], uVar4));
      bVar6 = *DAT_00f8;
      if (-1 < (char)bVar6) {
        bVar5 = (bVar6 & 0xf) * '\x02';
        {
			ushort fa = CONCAT11((&DAT_3f59)[param_1], (&DAT_3f55)[param_1]);
			g_ram[0xfa] = (byte)fa; g_ram[0xfb] = (byte)(fa >> 8);
			DAT_00fa = fa;
		}
        {
			ushort fc = CONCAT11((&DAT_3f61)[param_1], (&DAT_3f5d)[param_1]);
			g_ram[0xfc] = (byte)fc; g_ram[0xfd] = (byte)(fc >> 8);
			DAT_00fc = fc;
		}
        /* X := DAT_40ab (stream idx); Y was (pat<<1)&$1E then (pat>>3)&$0E */
        bVar6 = (&DAT_40ab)[param_1];
        (&DAT_3fd9)[bVar6] = g_ram[(ushort)(DAT_00fa + bVar5)];
        (&DAT_3fda)[bVar6] = g_ram[(ushort)(DAT_00fa + (byte)(bVar5 + 1))];
        bVar5 = (byte)((*DAT_00f8 >> 3) & 0x0e);
        (&DAT_4005)[bVar6] = g_ram[(ushort)(DAT_00fc + bVar5)];
        uVar4 = g_ram[(ushort)(DAT_00fc + (byte)(bVar5 + 1))];
        (&DAT_4006)[bVar6] = uVar4;
        /* PLX -- voice X restored; STA $3F81 / $3F7D */
        (&DAT_3f81)[param_1] = uVar4;
        (&DAT_3f7d)[param_1] = g_ram[(ushort)(DAT_00fc + bVar5)];
        bVar6 = (&DAT_40ab)[param_1];
        /*
         * $3C8F..$3CB4: if bit0 of $3F87 clear, 16-bit SEC SBC
         *   ($3F81:$3F7D) - ($3F69:$3F65) -> ($3FFC:$3FFB),Y
         * else copy ($3F69:$3F65) into ($3FFC:$3FFB),Y.
         */
        if(((&DAT_3f87)[param_1] & 1) == 0) {
          ushort cur = (ushort)((&DAT_3f7d)[param_1] |
          	((ushort)(&DAT_3f81)[param_1] << 8));
          ushort sub = (ushort)((&DAT_3f65)[param_1] |
          	((ushort)(&DAT_3f69)[param_1] << 8));
          ushort diff = (ushort)(cur - sub);
          (&DAT_3ffb)[bVar6] = (byte)diff;
          g_ram[(ushort)(bVar6 + 0x3ffc)] = (byte)(diff >> 8);
        } else {
          (&DAT_3ffb)[bVar6] = (&DAT_3f65)[param_1];
          g_ram[(ushort)(bVar6 + 0x3ffc)] = (&DAT_3f69)[param_1];
        }
        /*
         * $3CB7..$3CC7: update if ($3FF2:$3FF1) >= ($3FFC:$3FFB)
         * (CMP hi; BCC skip; BNE update; CMP lo; BCC skip).
         */
        {
          byte nlo = (&DAT_3ffb)[bVar6];
          byte nhi = g_ram[(ushort)(bVar6 + 0x3ffc)];
          byte clo = (&DAT_3ff1)[bVar6];
          byte chi = (&DAT_3ff2)[bVar6];
          int ge = (chi > nhi) || (chi == nhi && clo >= nlo);
          if(ge) {
            ushort next;
            /* $3CC9..$3CDC: SEC; ($3FFC:$3FFB)-1 -> ($3FF2:$3FF1) */
            (&DAT_3f41)[param_1] = 0x80;
            next = (ushort)((ushort)(nlo | ((ushort)nhi << 8)) - 1);
            (&DAT_3ff1)[bVar6] = (byte)next;
            (&DAT_3ff2)[bVar6] = (byte)(next >> 8);
            /*
             * $3CDF..$3CFF: if ($3FE8:$3FE7) >= ($3FF2:$3FF1)
             * then ($3FE8:$3FE7) = ($3FF2:$3FF1)-1.
             */
            {
              byte elo = (&DAT_3fe7)[bVar6];
              byte ehi = (&DAT_3fe8)[bVar6];
              byte tlo = (&DAT_3ff1)[bVar6];
              byte thi = (&DAT_3ff2)[bVar6];
              if((ehi > thi) || (ehi == thi && elo >= tlo)) {
                ushort e2 = (ushort)((ushort)(tlo | ((ushort)thi << 8)) - 1);
                (&DAT_3fe7)[bVar6] = (byte)e2;
                (&DAT_3fe8)[bVar6] = (byte)(e2 >> 8);
              }
            }
          }
        }
        (&DAT_3f8b)[param_1] = 0x80;
        cVar1 = (&DAT_3f6d)[param_1] + '\x01';
        (&DAT_3f6d)[param_1] = cVar1;
        if (cVar1 == '\0') {
          (&DAT_3f71)[param_1] = (&DAT_3f71)[param_1] + '\x01';
        }
        return;
      }
      DAT_3f86 = DAT_00f8[1];
      bVar5 = 2;
      DAT_3f85 = bVar6;
      if ((DAT_3f86 & 8) != 0) break;
LAB_3d66:
      if (((DAT_3f94 == '\0' && DAT_3f93 == '\0') && ((DAT_3f86 & 0x10) != 0)) &&
         (((&DAT_3fa2)[param_1] == '\0' ||
          (cVar1 = (&DAT_3fa2)[param_1] + -1, (&DAT_3fa2)[param_1] = cVar1, cVar1 != '\0')))) {
        (&DAT_3f6d)[param_1] = (&DAT_3fa6)[param_1];
        (&DAT_3f71)[param_1] = (&DAT_3faa)[param_1];
        DAT_3f94 = DAT_3f94 + '\x01';
      }
      else if (((DAT_3f94 == '\0' && DAT_3f93 == '\0') && ((DAT_3f86 & 0x40) != 0)) &&
              (((&DAT_3f96)[param_1] == '\0' ||
               (cVar1 = (&DAT_3f96)[param_1] + -1, (&DAT_3f96)[param_1] = cVar1, cVar1 != '\0')))) {
        (&DAT_3f6d)[param_1] = (&DAT_3f9a)[param_1];
        (&DAT_3f71)[param_1] = (&DAT_3f9e)[param_1];
        DAT_3f93 = DAT_3f93 + '\x01';
      }
      else {
        if ((DAT_3f86 & 0x80) != 0) {
          if (DAT_3f94 == '\0' && DAT_3f93 == '\0') {
            (&DAT_3f9a)[param_1] = GUEST_LO(DAT_00f8);
            (&DAT_3f9e)[param_1] = GUEST_HI(DAT_00f8);
            (&DAT_3f96)[param_1] = DAT_00f8[bVar5];
          }
          bVar5 = bVar5 + 1;
        }
        if ((DAT_3f86 & 0x20) != 0) {
          if (DAT_3f94 == '\0') {
            (&DAT_3fa6)[param_1] = GUEST_LO(DAT_00f8);
            (&DAT_3faa)[param_1] = GUEST_HI(DAT_00f8);
            (&DAT_3fa2)[param_1] = DAT_00f8[bVar5];
          }
          bVar5 = bVar5 + 1;
        }
        if ((DAT_3f86 & 3) != 0) {
          (&DAT_3f87)[param_1] = DAT_3f86 & 3;
          (&DAT_3f65)[param_1] = DAT_00f8[bVar5];
          (&DAT_3f69)[param_1] = DAT_00f8[(byte)(bVar5 + 1)];
          bVar5 = bVar5 + 2;
        }
        if ((DAT_3f85 & 0x20) != 0) {
          DAT_3a32 = (&DAT_3fd3)[(byte)(&DAT_40ab)[param_1]];
          (&DAT_3f8f)[param_1] = DAT_3a32;
          (&DAT_3fd3)[(byte)(&DAT_40ab)[param_1]] = 0;
          bVar6 = g_ram[(ushort)(DAT_00fe + (byte)(DAT_00f8[bVar5] * '\x02'))];
          bStack0000 = param_1;
          audio_voice(bVar6 + DAT_3fc6,
                   (char)g_ram[(ushort)(DAT_00fe + (byte)(DAT_00f8[bVar5] * '\x02' + 1))] + DAT_3fc7 +
                   CARRY1(bVar6,DAT_3fc6),DAT_3a32);
          bVar5 = bVar5 + 1;
          DAT_00f8 = GUEST_PTR(CONCAT11((&DAT_3f71)[bStack0000], (&DAT_3f6d)[bStack0000]));
          param_1 = bStack0000;
        }
        if ((DAT_3f85 & 0x10) != 0) {
          bVar5 = bVar5 + 1;
        }
        if ((DAT_3f85 & 8) != 0) {
          bVar8 = CARRY1(DAT_00f8[bVar5],DAT_3fc6);
          (&DAT_3f5d)[param_1] = DAT_00f8[bVar5] + DAT_3fc6;
          (&DAT_3f61)[param_1] = DAT_00f8[(byte)(bVar5 + 1)] + DAT_3fc7 + bVar8;
          bVar5 = bVar5 + 2;
        }
        if ((DAT_3f85 & 4) != 0) {
          bVar8 = CARRY1(DAT_00f8[bVar5],DAT_3fc6);
          (&DAT_3f55)[param_1] = DAT_00f8[bVar5] + DAT_3fc6;
          (&DAT_3f59)[param_1] = DAT_00f8[(byte)(bVar5 + 1)] + DAT_3fc7 + bVar8;
          bVar5 = bVar5 + 2;
        }
        if ((DAT_3f85 & 2) != 0) {
          DAT_3a32 = (&DAT_40ab)[param_1];
          if (DAT_00f8[bVar5] == 0xff) {
            bVar6 = 10;
            do {
              bVar2 = (char)g_ram[(ushort)(bVar6 + 0x3fc8)] + DAT_3a32;
              (&DAT_3fd3)[bVar2] = 0;
              (&DAT_3fd4)[bVar2] = 0;
              bVar6 = bVar6 - 1;
            } while (-1 < (char)bVar6);
            bVar5 = bVar5 + 1;
          }
          for (; (bVar6 = DAT_00f8[bVar5], bVar2 = bVar5, (char)bVar6 < '\0' &&
                 (bVar2 = bVar5 + 1, bVar6 != 0xff)); bVar5 = bVar5 + 3) {
            bVar6 = (bVar6 & 0x7f) + DAT_3a32;
            (&DAT_3fd3)[bVar6] = DAT_00f8[(byte)(bVar5 + 1)];
            (&DAT_3fd4)[bVar6] = DAT_00f8[(byte)(bVar5 + 2)];
          }
          bVar5 = bVar2;
          bVar6 = (&DAT_40ab)[param_1];
          (&DAT_3f45)[param_1] = (&DAT_3fe7)[bVar6];
          (&DAT_3f49)[param_1] = (&DAT_3fe8)[bVar6];
          (&DAT_3f4d)[param_1] = (&DAT_3ff1)[bVar6];
          (&DAT_3f51)[param_1] = (&DAT_3ff2)[bVar6];
        }
        bVar8 = CARRY1(bVar5,GUEST_LO(DAT_00f8));
        (&DAT_3f6d)[param_1] = bVar5 + GUEST_LO(DAT_00f8);
        (&DAT_3f71)[param_1] = GUEST_HI(DAT_00f8) + bVar8;
        if ((DAT_3f85 & 1) != 0) {
          bVar6 = (&DAT_3fba)[param_1];
          (&DAT_3fba)[param_1] = bVar6 << 1;
          if ((bool)(bVar6 >> 7)) {
            uVar4 = (&DAT_3fbe)[param_1];
            uVar7 = (&DAT_3fc2)[param_1];
          }
          else {
            bVar6 = (&DAT_3fae)[param_1];
            (&DAT_3fae)[param_1] = bVar6 << 1;
            if (!(bool)(bVar6 >> 7)) {
              (&DAT_3f34)[param_1] = 0;
              return;
            }
            uVar4 = (&DAT_3fb2)[param_1];
            uVar7 = (&DAT_3fb6)[param_1];
          }
          (&DAT_3f6d)[param_1] = uVar4;
          (&DAT_3f71)[param_1] = uVar7;
          DAT_3f95 = 0x80;
        }
      }
    }
    bVar8 = (bool)(DAT_3f95 >> 7);
    DAT_3f95 = DAT_3f95 << 1;
    if (bVar8) {
      bVar5 = 3;
      goto LAB_3d66;
    }
    if ((&DAT_3fae)[param_1] == '\0') {
      (&DAT_3fb2)[param_1] = uVar4;
      (&DAT_3fb6)[param_1] = GUEST_HI(DAT_00f8);
      (&DAT_3fae)[param_1] = 0x80;
    }
    else {
      (&DAT_3fbe)[param_1] = uVar4;
      (&DAT_3fc2)[param_1] = GUEST_HI(DAT_00f8);
      (&DAT_3fba)[param_1] = 0x80;
    }
    bVar6 = DAT_00f8[2];
    bVar5 = g_ram[(ushort)(DAT_00fe + (byte)(bVar6 * '\x02'))];
    bVar8 = CARRY1(bVar5,DAT_3fc6);
    (&DAT_3f6d)[param_1] = bVar5 + DAT_3fc6;
    (&DAT_3f71)[param_1] =
         (char)g_ram[(ushort)(DAT_00fe + (byte)(bVar6 * '\x02' + 1))] + DAT_3fc7 + bVar8;
  } while( true );
}
#endif /* GOZ_MUSIC_VM_INC */
