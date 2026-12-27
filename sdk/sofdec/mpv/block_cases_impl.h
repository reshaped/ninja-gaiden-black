// all three block decoders dispatch on the next nine bits. COEF and SKIP handle
// short codes inline. LONG_CODE, LONGEST_CODE and ESCAPE read the remaining
// bits of longer codes. continue starts the next code and break ends the block
case 0x1ff:
COEF(0, 1, 1);
COEF(0, 1, 1);
COEF(0, 1, 1);
SKIP(9);
continue;
case 0x1fe:
COEF(0, 1, 1);
COEF(0, 1, 1);
COEF(0, 1, 0);
SKIP(9);
continue;
case 0x1fd:
case 0x1fc:
COEF(0, 1, 1);
COEF(0, 1, 1);
SKIP(8);
break;
case 0x1fb:
case 0x1fa:
case 0x1f9:
case 0x1f8:
COEF(0, 1, 1);
COEF(0, 1, 1);
SKIP(6);
continue;
case 0x1f7:
COEF(0, 1, 1);
COEF(0, 1, 0);
COEF(0, 1, 1);
SKIP(9);
continue;
case 0x1f6:
COEF(0, 1, 1);
COEF(0, 1, 0);
COEF(0, 1, 0);
SKIP(9);
continue;
case 0x1f5:
case 0x1f4:
COEF(0, 1, 1);
COEF(0, 1, 0);
SKIP(8);
break;
case 0x1f3:
case 0x1f2:
case 0x1f1:
case 0x1f0:
COEF(0, 1, 1);
COEF(0, 1, 0);
SKIP(6);
continue;
case 0x1ef:
case 0x1ee:
case 0x1ed:
case 0x1ec:
case 0x1eb:
case 0x1ea:
case 0x1e9:
case 0x1e8:
case 0x1e7:
case 0x1e6:
case 0x1e5:
case 0x1e4:
case 0x1e3:
case 0x1e2:
case 0x1e1:
case 0x1e0:
COEF(0, 1, 1);
SKIP(5);
break;
case 0x1df:
case 0x1dd:
case 0x1dc:
COEF(0, 1, 1);
COEF(1, 1, 1);
SKIP(7);
continue;
case 0x1de:
COEF(0, 1, 1);
COEF(1, 1, 1);
SKIP(9);
break;
case 0x1db:
case 0x1d9:
case 0x1d8:
COEF(0, 1, 1);
COEF(1, 1, 0);
SKIP(7);
continue;
case 0x1da:
COEF(0, 1, 1);
COEF(1, 1, 0);
SKIP(9);
break;
case 0x1d7:
case 0x1d6:
COEF(0, 1, 1);
COEF(2, 1, 1);
SKIP(8);
continue;
case 0x1d5:
case 0x1d4:
COEF(0, 1, 1);
COEF(2, 1, 0);
SKIP(8);
continue;
case 0x1d3:
case 0x1d2:
COEF(0, 1, 1);
COEF(0, 2, 1);
SKIP(8);
continue;
case 0x1d1:
case 0x1d0:
COEF(0, 1, 1);
COEF(0, 2, 0);
SKIP(8);
continue;
case 0x1cf:
COEF(0, 1, 1);
COEF(3, 1, 1);
SKIP(9);
continue;
case 0x1ce:
COEF(0, 1, 1);
COEF(3, 1, 0);
SKIP(9);
continue;
case 0x1cd:
COEF(0, 1, 1);
COEF(4, 1, 1);
SKIP(9);
continue;
case 0x1cc:
COEF(0, 1, 1);
COEF(4, 1, 0);
SKIP(9);
continue;
case 0x1cb:
COEF(0, 1, 1);
COEF(0, 3, 1);
SKIP(9);
continue;
case 0x1ca:
COEF(0, 1, 1);
COEF(0, 3, 0);
SKIP(9);
continue;
case 0x1c9:
case 0x1c8:
case 0x1c7:
case 0x1c6:
case 0x1c5:
case 0x1c4:
case 0x1c3:
case 0x1c2:
case 0x1c1:
case 0x1c0:
COEF(0, 1, 1);
SKIP(3);
continue;
case 0x1bf:
COEF(0, 1, 0);
COEF(0, 1, 1);
COEF(0, 1, 1);
SKIP(9);
continue;
case 0x1be:
COEF(0, 1, 0);
COEF(0, 1, 1);
COEF(0, 1, 0);
SKIP(9);
continue;
case 0x1bd:
case 0x1bc:
COEF(0, 1, 0);
COEF(0, 1, 1);
SKIP(8);
break;
case 0x1bb:
case 0x1ba:
case 0x1b9:
case 0x1b8:
COEF(0, 1, 0);
COEF(0, 1, 1);
SKIP(6);
continue;
case 0x1b7:
COEF(0, 1, 0);
COEF(0, 1, 0);
COEF(0, 1, 1);
SKIP(9);
continue;
case 0x1b6:
COEF(0, 1, 0);
COEF(0, 1, 0);
COEF(0, 1, 0);
SKIP(9);
continue;
case 0x1b5:
case 0x1b4:
COEF(0, 1, 0);
COEF(0, 1, 0);
SKIP(8);
break;
case 0x1b3:
case 0x1b2:
case 0x1b1:
case 0x1b0:
COEF(0, 1, 0);
COEF(0, 1, 0);
SKIP(6);
continue;
case 0x1af:
case 0x1ae:
case 0x1ad:
case 0x1ac:
case 0x1ab:
case 0x1aa:
case 0x1a9:
case 0x1a8:
case 0x1a7:
case 0x1a6:
case 0x1a5:
case 0x1a4:
case 0x1a3:
case 0x1a2:
case 0x1a1:
case 0x1a0:
COEF(0, 1, 0);
SKIP(5);
break;
case 0x19f:
case 0x19d:
case 0x19c:
COEF(0, 1, 0);
COEF(1, 1, 1);
SKIP(7);
continue;
case 0x19e:
COEF(0, 1, 0);
COEF(1, 1, 1);
SKIP(9);
break;
case 0x19b:
case 0x199:
case 0x198:
COEF(0, 1, 0);
COEF(1, 1, 0);
SKIP(7);
continue;
case 0x19a:
COEF(0, 1, 0);
COEF(1, 1, 0);
SKIP(9);
break;
case 0x197:
case 0x196:
COEF(0, 1, 0);
COEF(2, 1, 1);
SKIP(8);
continue;
case 0x195:
case 0x194:
COEF(0, 1, 0);
COEF(2, 1, 0);
SKIP(8);
continue;
case 0x193:
case 0x192:
COEF(0, 1, 0);
COEF(0, 2, 1);
SKIP(8);
continue;
case 0x191:
case 0x190:
COEF(0, 1, 0);
COEF(0, 2, 0);
SKIP(8);
continue;
case 0x18f:
COEF(0, 1, 0);
COEF(3, 1, 1);
SKIP(9);
continue;
case 0x18e:
COEF(0, 1, 0);
COEF(3, 1, 0);
SKIP(9);
continue;
case 0x18d:
COEF(0, 1, 0);
COEF(4, 1, 1);
SKIP(9);
continue;
case 0x18c:
COEF(0, 1, 0);
COEF(4, 1, 0);
SKIP(9);
continue;
case 0x18b:
COEF(0, 1, 0);
COEF(0, 3, 1);
SKIP(9);
continue;
case 0x18a:
COEF(0, 1, 0);
COEF(0, 3, 0);
SKIP(9);
continue;
case 0x189:
case 0x188:
case 0x187:
case 0x186:
case 0x185:
case 0x184:
case 0x183:
case 0x182:
case 0x181:
case 0x180:
COEF(0, 1, 0);
SKIP(3);
continue;
case 0x17f:
case 0x17e:
case 0x17d:
case 0x17c:
case 0x17b:
case 0x17a:
case 0x179:
case 0x178:
case 0x177:
case 0x176:
case 0x175:
case 0x174:
case 0x173:
case 0x172:
case 0x171:
case 0x170:
case 0x16f:
case 0x16e:
case 0x16d:
case 0x16c:
case 0x16b:
case 0x16a:
case 0x169:
case 0x168:
case 0x167:
case 0x166:
case 0x165:
case 0x164:
case 0x163:
case 0x162:
case 0x161:
case 0x160:
case 0x15f:
case 0x15e:
case 0x15d:
case 0x15c:
case 0x15b:
case 0x15a:
case 0x159:
case 0x158:
case 0x157:
case 0x156:
case 0x155:
case 0x154:
case 0x153:
case 0x152:
case 0x151:
case 0x150:
case 0x14f:
case 0x14e:
case 0x14d:
case 0x14c:
case 0x14b:
case 0x14a:
case 0x149:
case 0x148:
case 0x147:
case 0x146:
case 0x145:
case 0x144:
case 0x143:
case 0x142:
case 0x141:
case 0x140:
case 0x13f:
case 0x13e:
case 0x13d:
case 0x13c:
case 0x13b:
case 0x13a:
case 0x139:
case 0x138:
case 0x137:
case 0x136:
case 0x135:
case 0x134:
case 0x133:
case 0x132:
case 0x131:
case 0x130:
case 0x12f:
case 0x12e:
case 0x12d:
case 0x12c:
case 0x12b:
case 0x12a:
case 0x129:
case 0x128:
case 0x127:
case 0x126:
case 0x125:
case 0x124:
case 0x123:
case 0x122:
case 0x121:
case 0x120:
case 0x11f:
case 0x11e:
case 0x11d:
case 0x11c:
case 0x11b:
case 0x11a:
case 0x119:
case 0x118:
case 0x117:
case 0x116:
case 0x115:
case 0x114:
case 0x113:
case 0x112:
case 0x111:
case 0x110:
case 0x10f:
case 0x10e:
case 0x10d:
case 0x10c:
case 0x10b:
case 0x10a:
case 0x109:
case 0x108:
case 0x107:
case 0x106:
case 0x105:
case 0x104:
case 0x103:
case 0x102:
case 0x101:
case 0x100:
SKIP(2);
break;
case 0x0ff:
case 0x0fd:
case 0x0fc:
COEF(1, 1, 1);
COEF(0, 1, 1);
SKIP(7);
continue;
case 0x0fe:
COEF(1, 1, 1);
COEF(0, 1, 1);
SKIP(9);
break;
case 0x0fb:
case 0x0f9:
case 0x0f8:
COEF(1, 1, 1);
COEF(0, 1, 0);
SKIP(7);
continue;
case 0x0fa:
COEF(1, 1, 1);
COEF(0, 1, 0);
SKIP(9);
break;
case 0x0f7:
case 0x0f6:
case 0x0f5:
case 0x0f4:
case 0x0f3:
case 0x0f2:
case 0x0f1:
case 0x0f0:
COEF(1, 1, 1);
SKIP(6);
break;
case 0x0ef:
case 0x0ee:
COEF(1, 1, 1);
COEF(1, 1, 1);
SKIP(8);
continue;
case 0x0ed:
case 0x0ec:
COEF(1, 1, 1);
COEF(1, 1, 0);
SKIP(8);
continue;
case 0x0eb:
COEF(1, 1, 1);
COEF(2, 1, 1);
SKIP(9);
continue;
case 0x0ea:
COEF(1, 1, 1);
COEF(2, 1, 0);
SKIP(9);
continue;
case 0x0e9:
COEF(1, 1, 1);
COEF(0, 2, 1);
SKIP(9);
continue;
case 0x0e8:
COEF(1, 1, 1);
COEF(0, 2, 0);
SKIP(9);
continue;
case 0x0e7:
case 0x0e6:
case 0x0e5:
case 0x0e4:
case 0x0e3:
case 0x0e2:
case 0x0e1:
case 0x0e0:
COEF(1, 1, 1);
SKIP(4);
continue;
case 0x0df:
case 0x0dd:
case 0x0dc:
COEF(1, 1, 0);
COEF(0, 1, 1);
SKIP(7);
continue;
case 0x0de:
COEF(1, 1, 0);
COEF(0, 1, 1);
SKIP(9);
break;
case 0x0db:
case 0x0d9:
case 0x0d8:
COEF(1, 1, 0);
COEF(0, 1, 0);
SKIP(7);
continue;
case 0x0da:
COEF(1, 1, 0);
COEF(0, 1, 0);
SKIP(9);
break;
case 0x0d7:
case 0x0d6:
case 0x0d5:
case 0x0d4:
case 0x0d3:
case 0x0d2:
case 0x0d1:
case 0x0d0:
COEF(1, 1, 0);
SKIP(6);
break;
case 0x0cf:
case 0x0ce:
COEF(1, 1, 0);
COEF(1, 1, 1);
SKIP(8);
continue;
case 0x0cd:
case 0x0cc:
COEF(1, 1, 0);
COEF(1, 1, 0);
SKIP(8);
continue;
case 0x0cb:
COEF(1, 1, 0);
COEF(2, 1, 1);
SKIP(9);
continue;
case 0x0ca:
COEF(1, 1, 0);
COEF(2, 1, 0);
SKIP(9);
continue;
case 0x0c9:
COEF(1, 1, 0);
COEF(0, 2, 1);
SKIP(9);
continue;
case 0x0c8:
COEF(1, 1, 0);
COEF(0, 2, 0);
SKIP(9);
continue;
case 0x0c7:
case 0x0c6:
case 0x0c5:
case 0x0c4:
case 0x0c3:
case 0x0c2:
case 0x0c1:
case 0x0c0:
COEF(1, 1, 0);
SKIP(4);
continue;
case 0x0bf:
case 0x0be:
COEF(2, 1, 1);
COEF(0, 1, 1);
SKIP(8);
continue;
case 0x0bd:
case 0x0bc:
COEF(2, 1, 1);
COEF(0, 1, 0);
SKIP(8);
continue;
case 0x0bb:
case 0x0ba:
case 0x0b9:
case 0x0b8:
COEF(2, 1, 1);
SKIP(7);
break;
case 0x0b7:
COEF(2, 1, 1);
COEF(1, 1, 1);
SKIP(9);
continue;
case 0x0b6:
COEF(2, 1, 1);
COEF(1, 1, 0);
SKIP(9);
continue;
case 0x0b5:
case 0x0b4:
case 0x0b3:
case 0x0b2:
case 0x0b1:
case 0x0b0:
COEF(2, 1, 1);
SKIP(5);
continue;
case 0x0af:
case 0x0ae:
COEF(2, 1, 0);
COEF(0, 1, 1);
SKIP(8);
continue;
case 0x0ad:
case 0x0ac:
COEF(2, 1, 0);
COEF(0, 1, 0);
SKIP(8);
continue;
case 0x0ab:
case 0x0aa:
case 0x0a9:
case 0x0a8:
COEF(2, 1, 0);
SKIP(7);
break;
case 0x0a7:
COEF(2, 1, 0);
COEF(1, 1, 1);
SKIP(9);
continue;
case 0x0a6:
COEF(2, 1, 0);
COEF(1, 1, 0);
SKIP(9);
continue;
case 0x0a5:
case 0x0a4:
case 0x0a3:
case 0x0a2:
case 0x0a1:
case 0x0a0:
COEF(2, 1, 0);
SKIP(5);
continue;
case 0x09f:
case 0x09e:
COEF(0, 2, 1);
COEF(0, 1, 1);
SKIP(8);
continue;
case 0x09d:
case 0x09c:
COEF(0, 2, 1);
COEF(0, 1, 0);
SKIP(8);
continue;
case 0x09b:
case 0x09a:
case 0x099:
case 0x098:
COEF(0, 2, 1);
SKIP(7);
break;
case 0x097:
COEF(0, 2, 1);
COEF(1, 1, 1);
SKIP(9);
continue;
case 0x096:
COEF(0, 2, 1);
COEF(1, 1, 0);
SKIP(9);
continue;
case 0x095:
case 0x094:
case 0x093:
case 0x092:
case 0x091:
case 0x090:
COEF(0, 2, 1);
SKIP(5);
continue;
case 0x08f:
case 0x08e:
COEF(0, 2, 0);
COEF(0, 1, 1);
SKIP(8);
continue;
case 0x08d:
case 0x08c:
COEF(0, 2, 0);
COEF(0, 1, 0);
SKIP(8);
continue;
case 0x08b:
case 0x08a:
case 0x089:
case 0x088:
COEF(0, 2, 0);
SKIP(7);
break;
case 0x087:
COEF(0, 2, 0);
COEF(1, 1, 1);
SKIP(9);
continue;
case 0x086:
COEF(0, 2, 0);
COEF(1, 1, 0);
SKIP(9);
continue;
case 0x085:
case 0x084:
case 0x083:
case 0x082:
case 0x081:
case 0x080:
COEF(0, 2, 0);
SKIP(5);
continue;
case 0x07f:
COEF(3, 1, 1);
COEF(0, 1, 1);
SKIP(9);
continue;
case 0x07e:
COEF(3, 1, 1);
COEF(0, 1, 0);
SKIP(9);
continue;
case 0x07d:
case 0x07c:
COEF(3, 1, 1);
SKIP(8);
break;
case 0x07b:
case 0x07a:
case 0x079:
case 0x078:
COEF(3, 1, 1);
SKIP(6);
continue;
case 0x077:
COEF(3, 1, 0);
COEF(0, 1, 1);
SKIP(9);
continue;
case 0x076:
COEF(3, 1, 0);
COEF(0, 1, 0);
SKIP(9);
continue;
case 0x075:
case 0x074:
COEF(3, 1, 0);
SKIP(8);
break;
case 0x073:
case 0x072:
case 0x071:
case 0x070:
COEF(3, 1, 0);
SKIP(6);
continue;
case 0x06f:
COEF(4, 1, 1);
COEF(0, 1, 1);
SKIP(9);
continue;
case 0x06e:
COEF(4, 1, 1);
COEF(0, 1, 0);
SKIP(9);
continue;
case 0x06d:
case 0x06c:
COEF(4, 1, 1);
SKIP(8);
break;
case 0x06b:
case 0x06a:
case 0x069:
case 0x068:
COEF(4, 1, 1);
SKIP(6);
continue;
case 0x067:
COEF(4, 1, 0);
COEF(0, 1, 1);
SKIP(9);
continue;
case 0x066:
COEF(4, 1, 0);
COEF(0, 1, 0);
SKIP(9);
continue;
case 0x065:
case 0x064:
COEF(4, 1, 0);
SKIP(8);
break;
case 0x063:
case 0x062:
case 0x061:
case 0x060:
COEF(4, 1, 0);
SKIP(6);
continue;
case 0x05f:
COEF(0, 3, 1);
COEF(0, 1, 1);
SKIP(9);
continue;
case 0x05e:
COEF(0, 3, 1);
COEF(0, 1, 0);
SKIP(9);
continue;
case 0x05d:
case 0x05c:
COEF(0, 3, 1);
SKIP(8);
break;
case 0x05b:
case 0x05a:
case 0x059:
case 0x058:
COEF(0, 3, 1);
SKIP(6);
continue;
case 0x057:
COEF(0, 3, 0);
COEF(0, 1, 1);
SKIP(9);
continue;
case 0x056:
COEF(0, 3, 0);
COEF(0, 1, 0);
SKIP(9);
continue;
case 0x055:
case 0x054:
COEF(0, 3, 0);
SKIP(8);
break;
case 0x053:
case 0x052:
case 0x051:
case 0x050:
COEF(0, 3, 0);
SKIP(6);
continue;
case 0x04f:
COEF(10, 1, 1);
SKIP(9);
continue;
case 0x04e:
COEF(10, 1, 0);
SKIP(9);
continue;
case 0x04d:
COEF(0, 5, 1);
SKIP(9);
continue;
case 0x04c:
COEF(0, 5, 0);
SKIP(9);
continue;
case 0x04b:
COEF(1, 3, 1);
SKIP(9);
continue;
case 0x04a:
COEF(1, 3, 0);
SKIP(9);
continue;
case 0x049:
COEF(3, 2, 1);
SKIP(9);
continue;
case 0x048:
COEF(3, 2, 0);
SKIP(9);
continue;
case 0x047:
COEF(11, 1, 1);
SKIP(9);
continue;
case 0x046:
COEF(11, 1, 0);
SKIP(9);
continue;
case 0x045:
COEF(12, 1, 1);
SKIP(9);
continue;
case 0x044:
COEF(12, 1, 0);
SKIP(9);
continue;
case 0x043:
COEF(0, 6, 1);
SKIP(9);
continue;
case 0x042:
COEF(0, 6, 0);
SKIP(9);
continue;
case 0x041:
COEF(13, 1, 1);
SKIP(9);
continue;
case 0x040:
COEF(13, 1, 0);
SKIP(9);
continue;
case 0x03f:
case 0x03d:
case 0x03c:
COEF(5, 1, 1);
SKIP(7);
continue;
case 0x03e:
COEF(5, 1, 1);
SKIP(9);
break;
case 0x03b:
case 0x039:
case 0x038:
COEF(5, 1, 0);
SKIP(7);
continue;
case 0x03a:
COEF(5, 1, 0);
SKIP(9);
break;
case 0x037:
case 0x035:
case 0x034:
COEF(1, 2, 1);
SKIP(7);
continue;
case 0x036:
COEF(1, 2, 1);
SKIP(9);
break;
case 0x033:
case 0x031:
case 0x030:
COEF(1, 2, 0);
SKIP(7);
continue;
case 0x032:
COEF(1, 2, 0);
SKIP(9);
break;
case 0x02f:
case 0x02d:
case 0x02c:
COEF(6, 1, 1);
SKIP(7);
continue;
case 0x02e:
COEF(6, 1, 1);
SKIP(9);
break;
case 0x02b:
case 0x029:
case 0x028:
COEF(6, 1, 0);
SKIP(7);
continue;
case 0x02a:
COEF(6, 1, 0);
SKIP(9);
break;
case 0x027:
case 0x025:
case 0x024:
COEF(7, 1, 1);
SKIP(7);
continue;
case 0x026:
COEF(7, 1, 1);
SKIP(9);
break;
case 0x023:
case 0x021:
case 0x020:
COEF(7, 1, 0);
SKIP(7);
continue;
case 0x022:
COEF(7, 1, 0);
SKIP(9);
break;
case 0x01f:
case 0x01e:
COEF(8, 1, 1);
SKIP(8);
continue;
case 0x01d:
case 0x01c:
COEF(8, 1, 0);
SKIP(8);
continue;
case 0x01b:
case 0x01a:
COEF(0, 4, 1);
SKIP(8);
continue;
case 0x019:
case 0x018:
COEF(0, 4, 0);
SKIP(8);
continue;
case 0x017:
case 0x016:
COEF(9, 1, 1);
SKIP(8);
continue;
case 0x015:
case 0x014:
COEF(9, 1, 0);
SKIP(8);
continue;
case 0x013:
case 0x012:
COEF(2, 2, 1);
SKIP(8);
continue;
case 0x011:
case 0x010:
COEF(2, 2, 0);
SKIP(8);
continue;
case 0x00f:
case 0x00e:
case 0x00d:
case 0x00c:
case 0x00b:
case 0x00a:
case 0x009:
case 0x008:
ESCAPE();
continue;
case 0x007:
case 0x006:
case 0x005:
case 0x004:
LONG_CODE(mpv->codes_11, 11);
continue;
case 0x003:
case 0x002:
LONG_CODE(mpv->codes_13, 13);
continue;
case 0x001:
LONG_CODE(mpv->codes_14, 14);
continue;
case 0x000:
LONGEST_CODE();
continue;
