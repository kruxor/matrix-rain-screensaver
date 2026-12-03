#ifndef UNICODE
#define UNICODE
#endif
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <mmsystem.h>
#include <GL/gl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <vector>

// Native Windows / OpenGL 1.1 implementation; no downloaded assets or runtimes.
struct Settings { int speed=100, density=88, size=16, brightness=100, glow=8, fade=35; } settings;
std::wstring folder;
bool saver=false, embedded=false, testing=false, running=true;
POINT mouseOrigin{};
double startup=0;
std::mt19937 rng(std::random_device{}());
float randomFloat(float a,float b) { return std::uniform_real_distribution<float>(a,b)(rng); }
int randomInt(int a,int b) { return std::uniform_int_distribution<int>(a,b)(rng); }
double now() { LARGE_INTEGER t,f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return double(t.QuadPart)/double(f.QuadPart); }
std::wstring iniPath() { return folder+L"Matrix Rain.ini"; }
int readSetting(const wchar_t* key,int fallback,int lo,int hi) {
    return std::clamp(int(GetPrivateProfileIntW(L"Matrix Rain",key,fallback,iniPath().c_str())),lo,hi);
}
void loadSettings() {
    settings.speed=readSetting(L"Speed",100,25,250);
    settings.density=readSetting(L"Density",88,15,100);
    settings.size=readSetting(L"CharacterSize",16,12,48);
    settings.brightness=readSetting(L"Brightness",100,20,100);
    settings.glow=readSetting(L"Glow",8,0,40);
    settings.fade=readSetting(L"StreamFade",35,0,100);
}
bool saveSettings() {
    const wchar_t* keys[]={L"Speed",L"Density",L"CharacterSize",L"Brightness",L"Glow",L"StreamFade"};
    int values[]={settings.speed,settings.density,settings.size,settings.brightness,settings.glow,settings.fade};
    bool ok=true;
    for(int i=0;i<6;++i) ok=WritePrivateProfileStringW(L"Matrix Rain",keys[i],std::to_wstring(values[i]).c_str(),iniPath().c_str()) && ok;
    return ok;
}
const std::wstring glyphs=L"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
    L"アイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘホマミムメモヤユヨラリルレロワヲン"
    L"あいうえおかきくけこさしすせそたちつてとなにぬねのはひふへほまみむめもやゆよらりるれろわをん"
    L"αβγδεζηθικλμνξοπρστυφχψωΣΠΩΦΨΔΛΘΞ"
    L"АБГДЖЗИЙЛПУФЦЧШЩЪЫЬЭЮЯ";
constexpr int tile=32,atlasWidth=512,atlasHeight=512;
std::vector<unsigned char> makeAtlas() {
    HDC dc=CreateCompatibleDC(nullptr);
    BITMAPINFO bi{}; bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth=atlasWidth; bi.bmiHeader.biHeight=-atlasHeight;
    bi.bmiHeader.biPlanes=1; bi.bmiHeader.biBitCount=32; bi.bmiHeader.biCompression=BI_RGB;
    void* bits=nullptr;
    HBITMAP bitmap=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!dc || !bitmap || !bits) { if(bitmap) DeleteObject(bitmap); if(dc) DeleteDC(dc); return {}; }
    auto oldBitmap=SelectObject(dc,bitmap);
    auto font=CreateFontW(26,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,SHIFTJIS_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,FIXED_PITCH,L"MS Gothic");
    auto oldFont=SelectObject(dc,font);
    SetBkColor(dc,RGB(0,0,0)); SetTextColor(dc,RGB(255,255,255)); SetBkMode(dc,TRANSPARENT);
    PatBlt(dc,0,0,atlasWidth,atlasHeight,BLACKNESS);
    for(size_t i=0;i<glyphs.size();++i) {
        RECT r{int(i%16)*tile,int(i/16)*tile,int(i%16+1)*tile,int(i/16+1)*tile};
        DrawTextW(dc,&glyphs[i],1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    }
    GdiFlush();
    auto* pixels=static_cast<unsigned char*>(bits);
    std::vector<unsigned char> rgba(atlasWidth*atlasHeight*4);
    for(size_t i=0;i<rgba.size();i+=4) {
        rgba[i]=rgba[i+1]=rgba[i+2]=255;
        rgba[i+3]=std::max({pixels[i],pixels[i+1],pixels[i+2]});
    }
    SelectObject(dc,oldFont); SelectObject(dc,oldBitmap); DeleteObject(font); DeleteObject(bitmap); DeleteDC(dc);
    return rgba;
}
struct Stream {
    int column=0,length=0; float head=0,speed=0,light=1,mutation=0,period=0;
    int wordStart=-1; float wordRemaining=0;
    int highlightIndex=-1; float highlightRemaining=0,highlightDuration=1,highlightDelay=0;
    float effectTime=0,holdTime=0,fadeTime=0,quietTime=0,recoverTime=0;
    std::vector<int> chars; std::vector<float> shades,decayThresholds;
    static float ease(float value) {
        value=std::clamp(value,0.f,1.f);
        return value*value*(3.f-2.f*value);
    }
    void seedFade() {
        float frequency=.35f+1.65f*settings.fade/100.f;
        holdTime=randomFloat(12,34)/frequency;
        fadeTime=randomFloat(3.5f,6.5f); quietTime=randomFloat(.8f,2.0f); recoverTime=randomFloat(2,3.5f);
        // Stagger cycles so some streams are already gently dissolving at startup.
        effectTime=randomFloat(0,holdTime+fadeTime+quietTime+recoverTime);
        decayThresholds.resize(length);
        for(int k=0;k<length;++k) {
            float fromTail=1.f-float(k)/std::max(1,length-1);
            decayThresholds[k]=.06f+.60f*fromTail+randomFloat(0,.12f);
        }
    }
    float glyphOpacity(int index) const {
        if(settings.fade==0 || effectTime<holdTime) return 1;
        float age=effectTime-holdTime;
        if(age<fadeTime) {
            float progress=age/fadeTime;
            // Stable thresholds let individual characters disappear smoothly,
            // mostly from the tail upward, instead of flickering each frame.
            float breakup=1.f-ease((progress-decayThresholds[index])/.24f);
            return (1.f-ease(progress))*breakup;
        }
        age-=fadeTime;
        if(age<quietTime) return 0;
        float progress=(age-quietTime)/recoverTime;
        return ease(progress)*ease((progress-decayThresholds[index]*.6f)/.35f);
    }
};
struct Vertex { float x,y,u,v,r,g,b,a; };
struct Surface {
    HWND window=nullptr; HDC dc=nullptr; HGLRC context=nullptr; GLuint atlas=0;
    int width=0,height=0; float cell=20; bool thumb=false;
    std::vector<Stream> streams; std::vector<Vertex> vertices;
    std::string renderer;
    void randomizeChars(Stream& s) {
        s.wordStart=-1; s.wordRemaining=0;
        s.highlightIndex=-1; s.highlightRemaining=0; s.highlightDelay=randomFloat(1,14);
        s.mutation=randomFloat(.06f,.3f);
        s.chars.resize(s.length); s.shades.resize(s.length);
        for(int k=0;k<s.length;++k) { s.chars[k]=randomInt(0,int(glyphs.size())-1); s.shades[k]=randomFloat(.65f,1); }
    }
    void seedStream(Stream& s) {
        float rows=height/cell;
        s.length=randomInt(std::max(4,int(rows*.55f)),std::max(5,int(rows*.9f)));
        s.period=rows+s.length+randomFloat(2,10);
        s.head=randomFloat(-10,rows+s.length);
        s.speed=randomFloat(4.5f,12.0f);
        randomizeChars(s);
        s.seedFade();
    }
    void resize() {
        RECT r{}; GetClientRect(window,&r); width=r.right; height=r.bottom;
        // Tiny Windows settings previews get enough columns to remain recognizable.
        cell=thumb ? std::max(6.f,settings.size*width/1200.f) : float(settings.size);
        streams.clear();
        for(int col=0;col<int(std::ceil(width/cell));++col) {
            if(randomFloat(0,100)>settings.density) continue;
            Stream s; s.column=col;
            // Mostly bright foreground streams, with a small number of dimmer streams behind them.
            s.light=randomFloat(0,1)<.16f ? randomFloat(.22f,.42f) : randomFloat(.84f,1.f);
            seedStream(s); streams.push_back(s);
            // Matched spacing and speed prevent two streams in a column from overlapping.
            if(randomFloat(0,1)<.78f) {
                s.light=randomFloat(0,1)<.24f ? randomFloat(.20f,.38f) : randomFloat(.78f,.94f);
                s.head-=s.period*.5f;
                if(s.head < -10) s.head+=s.period;
                randomizeChars(s); s.seedFade(); streams.push_back(s);
            }
        }
        vertices.reserve(size_t(width/cell+1)*48*12);
    }
    bool insertWord() {
        constexpr wchar_t word[]=L"kruxor";
        if(streams.empty()) return false;
        for(int attempt=0;attempt<40;++attempt) {
            auto& s=streams[randomInt(0,int(streams.size())-1)];
            if(s.wordStart>=0 || s.length<6 || s.light<.65f) continue;
            // Choose six visible characters, with room to keep falling down the screen.
            int first=std::max(0,int(std::ceil(s.head-height/cell*.55f)));
            int last=std::min(s.length-6,int(std::floor(s.head-5)));
            if(first>last) continue;
            int position=randomInt(first,last);
            if(s.glyphOpacity(position)<.75f || s.glyphOpacity(position+5)<.75f) continue;
            s.wordStart=position; s.wordRemaining=randomFloat(4,6);
            // Stream indices increase upward, so reverse indices to read top to bottom.
            for(int i=0;i<6;++i) s.chars[position+5-i]=int(glyphs.find(word[i]));
            return true;
        }
        return false;
    }
    bool init(const std::vector<unsigned char>& pixels) {
        dc=GetDC(window);
        PIXELFORMATDESCRIPTOR pfd{}; pfd.nSize=sizeof(pfd); pfd.nVersion=1;
        pfd.dwFlags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER;
        pfd.iPixelType=PFD_TYPE_RGBA; pfd.cColorBits=32; pfd.iLayerType=PFD_MAIN_PLANE;
        int format=ChoosePixelFormat(dc,&pfd);
        if(!format || !SetPixelFormat(dc,format,&pfd)) return false;
        context=wglCreateContext(dc);
        if(!context || !wglMakeCurrent(dc,context)) return false;
        auto name=glGetString(GL_RENDERER); renderer=name ? reinterpret_cast<const char*>(name) : "unknown";
        // Pace all monitors together. Waiting for vsync once per monitor would divide the frame rate.
        auto swapAddress=wglGetProcAddress("wglSwapIntervalEXT");
        BOOL(WINAPI* swapInterval)(int)=nullptr;
        std::memcpy(&swapInterval,&swapAddress,sizeof(swapInterval));
        if(swapAddress==reinterpret_cast<PROC>(1) || swapAddress==reinterpret_cast<PROC>(2) || swapAddress==reinterpret_cast<PROC>(3) || swapAddress==reinterpret_cast<PROC>(INT_PTR(-1))) swapInterval=nullptr;
        if(swapInterval) swapInterval(0);
        glGenTextures(1,&atlas); glBindTexture(GL_TEXTURE_2D,atlas);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,atlasWidth,atlasHeight,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        glEnable(GL_TEXTURE_2D); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA,GL_ONE);
        glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
        glEnableClientState(GL_VERTEX_ARRAY); glEnableClientState(GL_TEXTURE_COORD_ARRAY); glEnableClientState(GL_COLOR_ARRAY);
        resize(); return glGetError()==GL_NO_ERROR;
    }
    void quad(int glyph,float x,float y,float extent,float r,float g,float b,float alpha) {
        float u0=float((glyph%16)*tile)/atlasWidth, v0=float((glyph/16)*tile)/atlasHeight;
        float u1=u0+float(tile)/atlasWidth,v1=v0+float(tile)/atlasHeight;
        // Mirrored non-Latin glyphs give the familiar Matrix texture; kruxor stays readable.
        if(glyph>=62) std::swap(u0,u1);
        Vertex a{x,y,u0,v0,r,g,b,alpha},c{x+extent,y+extent,u1,v1,r,g,b,alpha};
        Vertex br{x+extent,y,u1,v0,r,g,b,alpha},bl{x,y+extent,u0,v1,r,g,b,alpha};
        vertices.insert(vertices.end(),{a,br,c,a,c,bl});
    }
    void draw(double dt,bool present=true) {
        wglMakeCurrent(dc,context);
        glViewport(0,0,width,height); glMatrixMode(GL_PROJECTION); glLoadIdentity();
        glOrtho(0,width,height,0,-1,1); glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        glClearColor(0,0,0,1); glClear(GL_COLOR_BUFFER_BIT); glBindTexture(GL_TEXTURE_2D,atlas);
        vertices.clear();
        for(auto& s:streams) {
            if(s.wordStart>=0) {
                s.wordRemaining-=float(dt);
                if(s.wordRemaining<=0) s.wordStart=-1;
            }
            s.head+=float(dt)*s.speed*settings.speed/100.f;
            if(s.head>height/cell+s.length) { s.head-=s.period; randomizeChars(s); }
            if(settings.fade>0) {
                float recoveryStart=s.holdTime+s.fadeTime+s.quietTime;
                float before=s.effectTime;
                s.effectTime+=float(dt);
                if(before<recoveryStart && s.effectTime>=recoveryStart) randomizeChars(s);
                float cycle=recoveryStart+s.recoverTime;
                if(s.effectTime>=cycle) s.effectTime-=cycle;
            }
            if(s.highlightRemaining>0) s.highlightRemaining=std::max(0.f,s.highlightRemaining-float(dt));
            else {
                s.highlightDelay-=float(dt);
                if(s.highlightDelay<=0) {
                    s.highlightIndex=randomInt(0,s.length-1);
                    s.highlightDuration=randomFloat(.8f,1.5f); s.highlightRemaining=s.highlightDuration;
                    s.highlightDelay=randomFloat(6,18);
                }
            }
            s.mutation-=float(dt);
            if(s.mutation<=0) {
                s.mutation=randomFloat(.08f,.25f);
                for(int k=0;k<s.length;++k) {
                    bool partOfWord=s.wordStart>=0 && k>=s.wordStart && k<s.wordStart+6;
                    if(!partOfWord && randomFloat(0,1)<.16f) s.chars[k]=randomInt(0,int(glyphs.size())-1);
                }
            }
            for(int k=s.length-1;k>=0;--k) {
                float y=(s.head-k)*cell;
                if(y < -cell || y>height) continue;
                float fade=.14f+.86f*std::pow(1.f-float(k)/s.length,.48f);
                float light=fade*s.shades[k]*s.light*settings.brightness/100.f*s.glyphOpacity(k);
                if(light<.002f) continue;
                // A short, eased highlight moves with a few characters, as in the recording.
                float highlight=0;
                if(s.highlightRemaining>0) {
                    float progress=1.f-s.highlightRemaining/s.highlightDuration;
                    float pulse=std::sin(progress*3.14159265f);
                    highlight=pulse*pulse*std::max(0.f,1.f-std::abs(k-s.highlightIndex)*.5f);
                }
                if(k==0) highlight=std::max(highlight,.65f);
                float red=.09f+.75f*highlight, blue=.025f+.46f*highlight;
                float x=s.column*cell;
                if(settings.glow>0) {
                    float pad=cell*.1f;
                    quad(s.chars[k],x-pad,y-pad,cell+pad*2,.03f,1,.08f,light*settings.glow/100.f);
                }
                quad(s.chars[k],x,y,cell,red,1,blue,light);
            }
        }
        if(!vertices.empty()) {
            glVertexPointer(2,GL_FLOAT,sizeof(Vertex),&vertices[0].x);
            glTexCoordPointer(2,GL_FLOAT,sizeof(Vertex),&vertices[0].u);
            glColorPointer(4,GL_FLOAT,sizeof(Vertex),&vertices[0].r);
            glDrawArrays(GL_TRIANGLES,0,GLsizei(vertices.size()));
        }
        if(present) SwapBuffers(dc);
    }
    bool snapshot(const std::wstring& path) {
        draw(0,false); glFinish();
        std::vector<unsigned char> pixels(size_t(width)*height*4);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        for(size_t i=0;i<pixels.size();i+=4) std::swap(pixels[i],pixels[i+2]);
        BITMAPFILEHEADER file{}; BITMAPINFOHEADER info{};
        file.bfType=0x4d42; file.bfOffBits=sizeof(file)+sizeof(info); file.bfSize=file.bfOffBits+DWORD(pixels.size());
        info.biSize=sizeof(info); info.biWidth=width; info.biHeight=height;
        info.biPlanes=1; info.biBitCount=32; info.biSizeImage=DWORD(pixels.size());
        HANDLE out=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(out==INVALID_HANDLE_VALUE) return false;
        DWORD written=0; bool ok=WriteFile(out,&file,sizeof(file),&written,nullptr) && written==sizeof(file);
        ok=WriteFile(out,&info,sizeof(info),&written,nullptr) && written==sizeof(info) && ok;
        ok=WriteFile(out,pixels.data(),DWORD(pixels.size()),&written,nullptr) && written==pixels.size() && ok;
        CloseHandle(out); return ok;
    }
    ~Surface() {
        if(context) { wglMakeCurrent(dc,context); if(atlas) glDeleteTextures(1,&atlas); wglMakeCurrent(nullptr,nullptr); wglDeleteContext(context); }
        if(dc && window) ReleaseDC(window,dc);
        if(window && IsWindow(window)) DestroyWindow(window);
    }
};
std::vector<std::unique_ptr<Surface>> surfaces;
LRESULT CALLBACK rainProc(HWND hwnd,UINT message,WPARAM wp,LPARAM lp) {
    switch(message) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(hwnd,&ps); EndPaint(hwnd,&ps); return 0; }
    case WM_SETCURSOR: if(saver) { SetCursor(nullptr); return TRUE; } break;
    case WM_MOUSEMOVE:
        if(saver && !testing && now()-startup>1) {
            POINT p; GetCursorPos(&p);
            if(std::abs(p.x-mouseOrigin.x)>5 || std::abs(p.y-mouseOrigin.y)>5) running=false;
        } return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if(!embedded && (saver || wp==VK_ESCAPE)) running=false;
        return 0;
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_MOUSEWHEEL:
        if(saver && !testing) running=false;
        return 0;
    case WM_ACTIVATEAPP: if(saver && !testing && !wp && now()-startup>1) running=false; break;
    case WM_SYSCOMMAND: if((wp&0xfff0)==SC_SCREENSAVE || (wp&0xfff0)==SC_MONITORPOWER) return 0; break;
    case WM_DISPLAYCHANGE: if(saver) running=false; break;
    case WM_CLOSE: running=false; return 0;
    case WM_DESTROY: if(embedded) running=false; return 0;
    }
    return DefWindowProcW(hwnd,message,wp,lp);
}
std::vector<RECT> monitors;
BOOL CALLBACK monitorProc(HMONITOR,HDC,LPRECT rect,LPARAM) { monitors.push_back(*rect); return TRUE; }

// A small native settings dialog, with no dependency on a web browser.
std::array<HWND,6> sliders{},readouts{};
bool configDone=false;
void updateReadouts() {
    for(int i=0;i<6;++i) {
        int v=int(SendMessageW(sliders[i],TBM_GETPOS,0,0));
        std::wstring value=std::to_wstring(v)+(i==2 ? L" px" : L"%"); SetWindowTextW(readouts[i],value.c_str());
    }
}
LRESULT CALLBACK configProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_HSCROLL) { updateReadouts(); return 0; }
    if(msg==WM_COMMAND) {
        if(LOWORD(wp)==100) {
            settings={}; int values[]={settings.speed,settings.density,settings.size,settings.brightness,settings.glow,settings.fade};
            for(int i=0;i<6;++i) SendMessageW(sliders[i],TBM_SETPOS,TRUE,values[i]);
            updateReadouts();
        }
        if(LOWORD(wp)==IDOK) {
            settings.speed=int(SendMessageW(sliders[0],TBM_GETPOS,0,0));
            settings.density=int(SendMessageW(sliders[1],TBM_GETPOS,0,0));
            settings.size=int(SendMessageW(sliders[2],TBM_GETPOS,0,0));
            settings.brightness=int(SendMessageW(sliders[3],TBM_GETPOS,0,0));
            settings.glow=int(SendMessageW(sliders[4],TBM_GETPOS,0,0));
            settings.fade=int(SendMessageW(sliders[5],TBM_GETPOS,0,0));
            if(!saveSettings()) { MessageBoxW(hwnd,L"The settings file could not be saved. Keep the screen saver in a folder you can write to.",L"Matrix Rain",MB_OK|MB_ICONERROR); return 0; }
            configDone=true;
        }
        if(LOWORD(wp)==IDCANCEL) configDone=true;
        return 0;
    }
    if(msg==WM_CLOSE) { configDone=true; return 0; }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
void configure(HWND owner) {
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_BAR_CLASSES}; InitCommonControlsEx(&controls);
    HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSW cls{}; cls.lpfnWndProc=configProc; cls.hInstance=instance;
    cls.lpszClassName=L"MatrixRainSettings"; cls.hCursor=LoadCursor(nullptr,IDC_ARROW); cls.hbrBackground=HBRUSH(COLOR_BTNFACE+1);
    RegisterClassW(&cls);
    RECT work{}; SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    int w=520,h=478;
    HWND hwnd=CreateWindowExW(WS_EX_DLGMODALFRAME,cls.lpszClassName,L"Matrix Rain - Settings",
        WS_CAPTION|WS_SYSMENU,(work.right-w)/2,(work.bottom-h)/2,w,h,owner,nullptr,instance,nullptr);
    auto add=[&](const wchar_t* type,const wchar_t* text,DWORD style,int x,int y,int cw,int ch,int id) {
        HWND child=CreateWindowExW(0,type,text,WS_CHILD|WS_VISIBLE|style,x,y,cw,ch,hwnd,HMENU(INT_PTR(id)),instance,nullptr);
        SendMessageW(child,WM_SETFONT,WPARAM(GetStockObject(DEFAULT_GUI_FONT)),TRUE); return child;
    };
    add(L"STATIC",L"Classic green rain. Smooth movement across every monitor.",0,24,20,470,24,0);
    const wchar_t* labels[]={L"Speed",L"Density",L"Character size",L"Brightness",L"Glow",L"Stream fade"};
    int values[]={settings.speed,settings.density,settings.size,settings.brightness,settings.glow,settings.fade};
    int mins[]={25,15,12,20,0,0},maxs[]={250,100,48,100,40,100};
    for(int i=0;i<6;++i) {
        int y=60+i*48;
        add(L"STATIC",labels[i],0,24,y+8,110,24,0);
        sliders[i]=add(TRACKBAR_CLASSW,L"",TBS_HORZ|TBS_NOTICKS|WS_TABSTOP,134,y,285,34,200+i);
        SendMessageW(sliders[i],TBM_SETRANGE,TRUE,MAKELPARAM(mins[i],maxs[i])); SendMessageW(sliders[i],TBM_SETPOS,TRUE,values[i]);
        SendMessageW(sliders[i],TBM_SETPAGESIZE,0,i==2 ? 2 : 10);
        readouts[i]=add(L"STATIC",L"",0,432,y+8,66,24,0);
    }
    add(L"STATIC",L"Stream fade: higher values dissolve streams more often.\nSet it to 0% for the original continuous rain.",0,24,353,470,40,0);
    add(L"BUTTON",L"Reset defaults",WS_TABSTOP,24,402,120,28,100);
    add(L"BUTTON",L"Save",WS_TABSTOP|BS_DEFPUSHBUTTON,292,402,90,28,IDOK);
    add(L"BUTTON",L"Cancel",WS_TABSTOP,396,402,90,28,IDCANCEL);
    updateReadouts(); ShowWindow(hwnd,SW_SHOW); SetForegroundWindow(hwnd);
    if(owner) EnableWindow(owner,FALSE);
    MSG message{};
    while(!configDone && GetMessageW(&message,nullptr,0,0)>0) if(!IsDialogMessageW(hwnd,&message)) { TranslateMessage(&message); DispatchMessageW(&message); }
    if(owner) { EnableWindow(owner,TRUE); SetForegroundWindow(owner); }
    DestroyWindow(hwnd);
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int) {
    // Physical monitor coordinates avoid gaps when monitors have different scaling settings.
    auto dpiAddress=GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetProcessDpiAwarenessContext");
    BOOL(WINAPI* dpiAware)(HANDLE)=nullptr; std::memcpy(&dpiAware,&dpiAddress,sizeof(dpiAware));
    if(dpiAware) dpiAware(reinterpret_cast<HANDLE>(INT_PTR(-4))); else SetProcessDPIAware();
    wchar_t path[32768]{}; GetModuleFileNameW(nullptr,path,32768); folder=path;
    folder=folder.substr(0,folder.find_last_of(L"\\/")+1); loadSettings();
    int argc=0; auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    std::wstring arg=argc>1 ? argv[1] : L"/c";
    std::transform(arg.begin(),arg.end(),arg.begin(),[](wchar_t ch){ return wchar_t(towlower(ch)); });
    auto handleArgument=[&]() -> HWND {
        size_t split=arg.find(L':'); std::wstring number=split!=std::wstring::npos ? arg.substr(split+1) : argc>2 ? argv[2] : L"";
        return reinterpret_cast<HWND>(uintptr_t(_wcstoui64(number.c_str(),nullptr,10)));
    };
    bool benchmark=arg==L"/benchmark"; testing=arg==L"/test" || benchmark;
    if(arg.rfind(L"/c",0)==0 || arg.rfind(L"-c",0)==0) {
        HWND owner=handleArgument(); LocalFree(argv); configure(IsWindow(owner) ? owner : nullptr); return 0;
    }
    if(arg.rfind(L"/a",0)==0) { LocalFree(argv); return 0; }
    embedded=arg.rfind(L"/p",0)==0 || arg.rfind(L"-p",0)==0;
    HWND parent=embedded ? handleArgument() : nullptr;
    saver=arg==L"/s" || arg==L"-s" || benchmark;
    bool timed=argc>2 && !embedded;
    double seconds=timed ? std::clamp(_wtof(argv[2]),1.,3600.) : testing ? (benchmark ? 8. : 3.) : 0.;
    LocalFree(argv);
    if(embedded && (!parent || !IsWindow(parent))) return 1;
    WNDCLASSW cls{}; cls.style=CS_OWNDC; cls.lpfnWndProc=rainProc; cls.hInstance=instance;
    cls.lpszClassName=L"MatrixRainSurface"; cls.hCursor=LoadCursor(nullptr,IDC_ARROW);
    RegisterClassW(&cls);
    EnumDisplayMonitors(nullptr,nullptr,monitorProc,0);
    std::ofstream report;
    if(testing) { rng.seed(2026); report.open(std::string(folder.begin(),folder.end())+(benchmark ? "benchmark.txt" : "verification.txt")); }
    if(report) {
        report << "Matrix Rain 0.4 - " << (benchmark ? "hidden rendering benchmark" : "render verification") << "\nConnected monitors: " << monitors.size() << "\nStream fade: " << settings.fade << "%\nGlyph count: " << glyphs.size() << "\n";
        for(size_t i=0;i<monitors.size();++i) report << "Monitor " << i+1 << ": " << monitors[i].right-monitors[i].left << " x " << monitors[i].bottom-monitors[i].top << " at " << monitors[i].left << ", " << monitors[i].top << "\n";
    }
    if(!saver) monitors={RECT{0,0,1000,620}};
    auto pixels=makeAtlas();
    if(pixels.empty()) { MessageBoxW(nullptr,L"Could not create the character texture.",L"Matrix Rain",MB_OK|MB_ICONERROR); return 1; }
    startup=now(); GetCursorPos(&mouseOrigin);
    for(const auto& rect:monitors) {
        auto s=std::make_unique<Surface>(); s->thumb=embedded;
        DWORD style=embedded ? WS_CHILD : saver ? WS_POPUP : WS_OVERLAPPEDWINDOW;
        DWORD exStyle=saver ? WS_EX_TOPMOST|WS_EX_TOOLWINDOW : 0;
        int x=saver ? rect.left : CW_USEDEFAULT,y=saver ? rect.top : CW_USEDEFAULT;
        int w=rect.right-rect.left,h=rect.bottom-rect.top;
        if(embedded) { RECT r; GetClientRect(parent,&r); x=y=0; w=r.right; h=r.bottom; }
        else if(!saver) { RECT r{0,0,w,h}; AdjustWindowRectEx(&r,style,FALSE,exStyle); w=r.right-r.left; h=r.bottom-r.top; }
        s->window=CreateWindowExW(exStyle,cls.lpszClassName,L"Matrix Rain - Preview (Esc to close)",style,x,y,w,h,parent,nullptr,instance,nullptr);
        if(!s->window || !s->init(pixels)) {
            if(report) report << "ERROR: Could not initialize OpenGL\n";
            if(!testing) MessageBoxW(nullptr,L"The graphics renderer could not start. Check the graphics driver.",L"Matrix Rain",MB_OK|MB_ICONERROR);
            return 1;
        }
        if(report) report << "Surface " << surfaces.size()+1 << ": " << s->width << " x " << s->height << "; OpenGL renderer: " << s->renderer << "\n";
        if(!testing) ShowWindow(s->window,embedded ? SW_SHOWNOACTIVATE : SW_SHOW);
        surfaces.push_back(std::move(s));
    }
    if(surfaces.empty()) return 1;
    if(saver && !testing) { SetForegroundWindow(surfaces[0]->window); SetFocus(surfaces[0]->window); }
    // A frame deadline and high-resolution timer keep animation independent of message traffic.
    auto timerAddress=GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"CreateWaitableTimerExW");
    HANDLE(WINAPI* createTimer)(LPSECURITY_ATTRIBUTES,LPCWSTR,DWORD,DWORD)=nullptr;
    std::memcpy(&createTimer,&timerAddress,sizeof(createTimer));
    HANDLE timer=createTimer ? createTimer(nullptr,nullptr,2,TIMER_ALL_ACCESS) : nullptr;
    if(!timer) timer=CreateWaitableTimerW(nullptr,FALSE,nullptr);
    timeBeginPeriod(1);
    double previous=now(),deadline=previous; startup=previous;
    int frames=0; double renderTotal=0,renderMax=0; bool captured=false; unsigned int glError=0;
    double nextWord=previous+randomFloat(3,7);
    int wordCount=0; bool wordCaptured=false; Surface* wordSurface=nullptr;
    MSG message{};
    while(running) {
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
            if(message.message==WM_QUIT) { running=false; break; }
            TranslateMessage(&message); DispatchMessageW(&message);
        }
        if(!running || (seconds>0 && now()-startup>=seconds)) break;
        if(embedded) {
            if(!IsWindow(parent)) break;
            RECT r; GetClientRect(parent,&r);
            if(r.right!=surfaces[0]->width || r.bottom!=surfaces[0]->height) MoveWindow(surfaces[0]->window,0,0,r.right,r.bottom,FALSE);
        }
        double t=now();
        if(t<deadline) {
            if(timer) { LARGE_INTEGER due; due.QuadPart=-std::max<LONGLONG>(1,LONGLONG((deadline-t)*10000000)); SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE); MsgWaitForMultipleObjectsEx(1,&timer,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE); }
            else MsgWaitForMultipleObjectsEx(0,nullptr,DWORD(std::max(1.,(deadline-t)*1000)),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            continue;
        }
        double dt=std::clamp(t-previous,0.,.1); previous=t;
        if(t>=nextWord) {
            auto& chosen=surfaces[randomInt(0,int(surfaces.size())-1)];
            if(chosen->insertWord()) { ++wordCount; wordSurface=chosen.get(); nextWord=t+randomFloat(8,18); }
            else nextWord=t+2;
        }
        for(auto& s:surfaces) {
            RECT r; GetClientRect(s->window,&r);
            if(r.right!=s->width || r.bottom!=s->height) s->resize();
            if(s->width>0 && s->height>0) s->draw(dt);
        }
        if(testing) {
            glFinish(); unsigned int error=glGetError(); if(error) glError=error;
            if(!benchmark && !captured && t-startup>1) { captured=surfaces[0]->snapshot(folder+L"Preview.bmp"); }
            if(!benchmark && !wordCaptured && wordSurface) wordCaptured=wordSurface->snapshot(folder+L"Kruxor preview.bmp");
        }
        double render=now()-t; renderTotal+=render; renderMax=std::max(renderMax,render); ++frames;
        deadline+=1./60.; if(deadline<now()) deadline=now();
    }
    double elapsed=now()-startup;
    if(report) {
        report << "Frames: " << frames << "\nElapsed seconds: " << elapsed << "\nAverage frames/sec: " << frames/elapsed;
        report << "\nAverage render work, ms: " << renderTotal/std::max(1,frames)*1000 << "\nMaximum render work, ms: " << renderMax*1000;
        report << "\nOpenGL error: " << glError << "\nSnapshot saved: " << (captured ? "yes" : "no (benchmark does not capture)") << "\n";
        report << "Kruxor appearances: " << wordCount << "\n";
        report << "Hidden-window results measure rendering only; visible presentation and mixed refresh rates require user testing.\n";
    }
    timeEndPeriod(1); if(timer) CloseHandle(timer);
    surfaces.clear(); return glError ? 1 : 0;
}
