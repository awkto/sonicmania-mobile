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
    @Test public void byteOrderMark() throws Exception {
        File f=File.createTempFile("mod",".ini");
        try {
            try(Writer w=new OutputStreamWriter(new FileOutputStream(f),"UTF-8")) { w.write("\ufeffName=Sample\r\n"); }
            assertEquals("Sample",ModRules.read(f).get("name"));
        } finally { f.delete(); }
    }
    @Test public void onlyGameFilesAreAskedAbout() {
        for(String s:new String[]{"Sonic1.GIF","a.bin","b.ogg","c.wav"}) assertTrue(ModRules.gameFile(s));
        for(String s:new String[]{"preview.png","readme.txt","link.url","setup.exe"}) assertFalse(ModRules.gameFile(s));
    }
    @Test public void freeTextBecomesAComment() throws Exception {
        File f=File.createTempFile("mod",".ini");
        try {
            try(Writer w=new OutputStreamWriter(new FileOutputStream(f),"UTF-8")) { w.write("\ufeffName=Caf\u00e9\r\n\r\nMore coming soon."); }
            ModRules.repair(f);
            assertEquals("Caf\u00e9",ModRules.read(f).get("name"));
            assertEquals("Name=Caf\u00e9\n\n; More coming soon.\n",new String(java.nio.file.Files.readAllBytes(f.toPath()),"UTF-8"));
        } finally { f.delete(); }
    }
}
