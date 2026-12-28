// SPDX-License-Identifier: MIT
package org.rems.rsdkv5;

import java.io.*;
import java.nio.*;

// Read the exported version bytes without running library constructors.
final class ElfCheck {
    static void validate(File file) throws IOException {
        try(RandomAccessFile in=new RandomAccessFile(file,"r")) {
            if(in.length()<64 || in.readInt()!=0x7f454c46 || in.read()!=2 || in.read()!=1)
                throw new IOException("This is not an Android arm64 library.");
            ByteBuffer elf=in.getChannel().map(java.nio.channels.FileChannel.MapMode.READ_ONLY,0,in.length()).order(ByteOrder.LITTLE_ENDIAN);
            if(elf.getShort(18)!=183 || elf.getShort(16)!=3) throw new IOException("Its code is for another kind of processor (it needs arm64).");
            int sh=(int)elf.getLong(40), count=elf.getShort(60)&65535;
            if(count==0) return; // Stripped section table. The engine checks the loaded symbols.
            boolean version=false,link=false;
            for(int i=0;i<count;i++) {
                int section=sh+i*64;
                if(elf.getInt(section+4)!=11) continue; // SHT_DYNSYM
                int strings=(int)elf.getLong(sh+64*elf.getInt(section+40)+24);
                int start=(int)elf.getLong(section+24), n=(int)(elf.getLong(section+32)/24);
                if(n<0 || n>1000000) throw new IOException("Invalid library.");
                for(int j=0;j<n;j++) {
                    int sym=start+j*24;
                    int idx=elf.getShort(sym+6)&65535;
                    if(idx==0) continue;
                    int off=strings+elf.getInt(sym);
                    StringBuilder name=new StringBuilder();
                    for(int k=0;k<14 && elf.get(off+k)!=0;k++) name.append((char)elf.get(off+k));
                    if("LinkModLogic".contentEquals(name)) link=true;
                    if("modInfo".contentEquals(name)) {
                        int s=sh+64*idx;
                        int pos=(int)(elf.getLong(s+24)+elf.getLong(sym+8)-elf.getLong(s+16));
                        if(elf.get(pos)!=3) throw new IOException("It was made for another version of the game engine (this app has revision 3).");
                        if(elf.get(pos+2)!=2) throw new IOException("It was made for another version of the mod loader (this app has version 2).");
                        version=true;
                    }
                }
            }
            if(!version || !link) throw new IOException("Its library is not a Sonic Mania mod ("+(!version?"modInfo":"LinkModLogic")+" is missing).");
        } catch(RuntimeException e) { throw new IOException("Damaged Android library."); }
    }
}
