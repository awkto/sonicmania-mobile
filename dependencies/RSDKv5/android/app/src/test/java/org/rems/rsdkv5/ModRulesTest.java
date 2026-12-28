package org.rems.rsdkv5;

import org.junit.Test;
import static org.junit.Assert.*;
import java.io.*;

public class ModRulesTest {
    @Test public void paths() throws Exception {
        assertEquals("Data/Music/file",ModRules.safe("./Data\\Music/file"));
        for(String s:new String[]{"/absolute","C:/drive","one/../two","..\\x","a//b","x\0y"})
            assertThrows(IOException.class,()->ModRules.safe(s));
    }
    @Test public void formats() throws Exception {
        for(String magic:new String[]{"PK\003\004","7z\274\257\047\034","Rar!","BZh","\037\213","\3757zXZ"}) {
            byte[] h=magic.getBytes("ISO-8859-1");
            assertTrue(ModRules.archive(h,h.length));
        }
        assertThrows(IOException.class,()->ModRules.archive("RSDKv5".getBytes(),6));
        assertFalse(ModRules.archive("GIF89a".getBytes(),6));
    }
    @Test public void loose() throws Exception {
        assertArrayEquals(new String[]{"Music","SoundFX"},ModRules.places("theme.OGG"));
        assertThrows(IOException.class,()->ModRules.places("code.DLL"));
        assertThrows(IOException.class,()->ModRules.places("code.so"));
    }
    @Test public void metadata() throws Exception {
        File f=File.createTempFile("mod",".ini");
        try {
            try(Writer w=new FileWriter(f)) { w.write("NAME = \"Sample\"\nVersion=2"); }
            assertEquals("Sample",ModRules.read(f).get("name"));
            try(Writer w=new FileWriter(f)) { w.write("bad"); }
            assertThrows(IOException.class,()->ModRules.read(f));
        } finally { f.delete(); }
    }
}
