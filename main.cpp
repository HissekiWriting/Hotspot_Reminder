#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <shellapi.h>
#include <wlanapi.h>
#include <string>
#include <sstream>
#include <vector>
#include <algorithm>

using std::wstring;
constexpr wchar_t settings[] = L"Software\\HotspotReminder";
constexpr wchar_t runKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t app[] = L"HotspotReminder";
constexpr wchar_t title[] = L"热点提示器";
constexpr wchar_t warning[] = L"移动热点连接中";
constexpr UINT trayEvent = WM_APP + 1;
HWND mainWnd, overlay, editor, startup, statusLabel;
HFONT uiFont, alertFont;
NOTIFYICONDATA tray{};
UINT taskbarCreated;
std::vector<wstring> names;
bool active = false;
int scale(int n) {
    static int dpi = [] {
        HDC dc = GetDC(nullptr);
        int d = GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(nullptr, dc);
        return d;
    }();
    return MulDiv(n, dpi, 96);
}

wstring readValue(const wchar_t* key, const wchar_t* name) {
    DWORD bytes = 0;
    if (RegGetValue(HKEY_CURRENT_USER,key,name,RRF_RT_REG_SZ,nullptr,nullptr,&bytes))
        return {};
    std::vector<wchar_t> data(bytes/sizeof(wchar_t)+1);
    if (RegGetValue(HKEY_CURRENT_USER,key,name,RRF_RT_REG_SZ,nullptr,data.data(),&bytes))
        return {};
    return data.data();
}

bool writeValue(const wchar_t* key, const wchar_t* name, const wstring& value) {
    return RegSetKeyValue(HKEY_CURRENT_USER,key,name,REG_SZ,value.c_str(),
                          DWORD((value.size()+1)*sizeof(wchar_t))) == ERROR_SUCCESS;
}

std::vector<wstring> parse(const wstring& text) {
    std::wistringstream input(text);
    std::vector<wstring> result;
    wstring line;
    while (std::getline(input,line)) {
        if (!line.empty() && line.back()==L'\r') line.pop_back();
        if (!line.empty()) result.push_back(line);
    }
    return result;
}

wstring decode(const DOT11_SSID& ssid) {
    if (!ssid.uSSIDLength || ssid.uSSIDLength > sizeof(ssid.ucSSID)) return {};
    wchar_t buffer[32];
    for (UINT cp : {UINT(CP_UTF8), UINT(CP_ACP)}) {
        int count = MultiByteToWideChar(cp,MB_ERR_INVALID_CHARS,
            reinterpret_cast<const char*>(ssid.ucSSID),ssid.uSSIDLength,buffer,32);
        if (count) return wstring(buffer,count);
    }
    return {};
}

void flash() {
    HWND bar = FindWindow(L"Shell_TrayWnd",nullptr);
    HWND area = FindWindowEx(bar,nullptr,L"TrayNotifyWnd",nullptr);
    RECT rect{};
    int right = GetSystemMetrics(SM_CXSCREEN);
    int bottom = GetSystemMetrics(SM_CYSCREEN);
    int x = right-scale(160);
    // Windows 11 combines Wi-Fi, volume and battery into one group.
    if (area && GetWindowRect(area,&rect) && rect.bottom==bottom &&
        rect.right-rect.left >= scale(160)) {
        HWND clock = FindWindowEx(area,nullptr,L"TrayClockWClass",nullptr);
        RECT c{};
        if (clock && GetWindowRect(clock,&c)) x = c.left-scale(84);
        x = std::max<int>(rect.left,x);
    }
    SetWindowPos(overlay,HWND_TOPMOST,x,bottom-scale(12),scale(88),scale(12),
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void refresh() {
    HANDLE client{};
    DWORD version;
    DWORD error = WlanOpenHandle(2,nullptr,&version,&client);
    WLAN_INTERFACE_INFO_LIST* list = nullptr;
    bool match = false;
    wstring current;
    if (!error) error = WlanEnumInterfaces(client,nullptr,&list);
    if (list) {
        for (DWORD i=0;i<list->dwNumberOfItems;++i) {
            auto& iface = list->InterfaceInfo[i];
            if (iface.isState != wlan_interface_state_connected) continue;
            void* data = nullptr;
            DWORD size;
            DWORD result = WlanQueryInterface(client,&iface.InterfaceGuid,
                wlan_intf_opcode_current_connection,nullptr,&size,&data,nullptr);
            if (result) { error=result; continue; }
            auto info = static_cast<WLAN_CONNECTION_ATTRIBUTES*>(data);
            current = decode(info->wlanAssociationAttributes.dot11Ssid);
            WlanFreeMemory(data);
            match = std::find(names.begin(),names.end(),current)!=names.end();
            if (match) break;
        }
        WlanFreeMemory(list);
    }
    if (client) WlanCloseHandle(client,nullptr);
    wstring status = L"未连接 Wi-Fi";
    if (!current.empty()) status = (match ? L"已匹配热点  ·  " : L"当前 Wi-Fi  ·  ")+current;
    else if (error==ERROR_ACCESS_DENIED) status=L"无法读取 Wi-Fi，请检查 Windows 位置权限";
    else if (error) status=L"无法读取 Wi-Fi，错误码 "+std::to_wstring(error);
    SetWindowText(statusLabel,status.c_str());
    if (active==match) return;
    active=match;
    if (active) {
        flash();
        SetTimer(mainWnd,2,700,nullptr);
    } else {
        KillTimer(mainWnd,2);
        ShowWindow(overlay,SW_HIDE);
    }
}

void showSettings() {
    ShowWindow(mainWnd,SW_RESTORE);
    SetForegroundWindow(mainWnd);
    SetFocus(editor);
}

void save() {
    std::vector<wchar_t> text(GetWindowTextLength(editor)+1);
    GetWindowText(editor,text.data(),int(text.size()));
    if (!writeValue(settings,L"Networks",text.data())) {
        MessageBox(mainWnd,L"无法保存热点名单。",title,MB_ICONERROR);
        return;
    }
    names=parse(text.data());
    refresh();
    wchar_t path[MAX_PATH];
    DWORD count=GetModuleFileName(nullptr,path,MAX_PATH);
    bool ok;
    if (SendMessage(startup,BM_GETCHECK,0,0)==BST_CHECKED)
        ok=count && count<MAX_PATH && writeValue(runKey,app,L"\""+wstring(path)+L"\"");
    else {
        LONG result=RegDeleteKeyValue(HKEY_CURRENT_USER,runKey,app);
        ok=result==ERROR_SUCCESS || result==ERROR_FILE_NOT_FOUND;
    }
    if (!ok) MessageBox(mainWnd,L"名单已保存，但登录启动设置失败。",title,MB_ICONERROR);
    else ShowWindow(mainWnd,SW_HIDE);
}

LRESULT CALLBACK process(HWND wnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg==WM_PAINT && wnd==overlay) {
        PAINTSTRUCT ps;
        HDC dc=BeginPaint(wnd,&ps);
        RECT r;
        GetClientRect(wnd,&r);
        FillRect(dc,&r,(HBRUSH)GetStockObject(BLACK_BRUSH));
        SelectObject(dc,alertFont);
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,RGB(255,36,36));
        DrawText(dc,warning,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        EndPaint(wnd,&ps);
        return 0;
    }
    if (wnd && wnd==mainWnd) {
        if (msg==taskbarCreated) Shell_NotifyIcon(NIM_ADD,&tray);
        switch (msg) {
        case WM_TIMER:
            if (w==1) refresh();
            else if (active) {
                if (IsWindowVisible(overlay)) ShowWindow(overlay,SW_HIDE);
                else flash();
            }
            return 0;
        case trayEvent:
            if (l==WM_LBUTTONUP) showSettings();
            if (l==WM_RBUTTONUP) {
                POINT p;
                GetCursorPos(&p);
                HMENU menu=CreatePopupMenu();
                AppendMenu(menu,MF_STRING,10,L"设置");
                AppendMenu(menu,MF_STRING,11,L"退出");
                SetForegroundWindow(wnd);
                TrackPopupMenu(menu,TPM_RIGHTBUTTON,p.x,p.y,0,wnd,nullptr);
                DestroyMenu(menu);
                PostMessage(wnd,WM_NULL,0,0);
            }
            return 0;
        case WM_COMMAND:
            switch (LOWORD(w)) {
            case IDOK: save(); break;
            case 10: showSettings(); break;
            case 11: DestroyWindow(wnd); break;
            }
            return 0;
        case WM_CLOSE:
            ShowWindow(wnd,SW_HIDE);
            return 0;
        case WM_DESTROY:
            Shell_NotifyIcon(NIM_DELETE,&tray);
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProc(wnd,msg,w,l);
}

HWND control(const wchar_t* cls,const wchar_t* text,DWORD style,
             int x,int y,int width,int height,int id=0) {
    HWND h=CreateWindow(cls,text,WS_CHILD|WS_VISIBLE|style,scale(x),scale(y),
        scale(width),scale(height),mainWnd,(HMENU)(INT_PTR)id,nullptr,nullptr);
    SendMessage(h,WM_SETFONT,(WPARAM)uiFont,TRUE);
    return h;
}

int WINAPI WinMain(HINSTANCE instance,HINSTANCE,LPSTR,int) {
    SetProcessDPIAware();
    if (HWND existing=FindWindow(app,title)) {
        ShowWindow(existing,SW_RESTORE);
        SetForegroundWindow(existing);
        return 0;
    }
    WNDCLASS wc{};
    wc.lpfnWndProc=process;
    wc.hInstance=instance;
    wc.hIcon=LoadIcon(nullptr,IDI_INFORMATION);
    wc.hCursor=LoadCursor(nullptr,IDC_ARROW);
    wc.hbrBackground=(HBRUSH)(COLOR_BTNFACE+1);
    wc.lpszClassName=app;
    if (!RegisterClass(&wc)) return 1;
    DWORD style=WS_CAPTION|WS_SYSMENU;
    RECT r{0,0,scale(400),scale(320)};
    AdjustWindowRect(&r,style,FALSE);
    mainWnd=CreateWindow(app,title,style,CW_USEDEFAULT,CW_USEDEFAULT,
        r.right-r.left,r.bottom-r.top,nullptr,nullptr,instance,nullptr);
    overlay=CreateWindowEx(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|
        WS_EX_TOOLWINDOW|WS_EX_TOPMOST,app,L"",WS_POPUP,0,0,0,0,nullptr,nullptr,instance,nullptr);
    if (!mainWnd || !overlay) return 1;
    SetLayeredWindowAttributes(overlay,RGB(0,0,0),255,LWA_COLORKEY);
    uiFont=CreateFont(-scale(15),0,0,0,400,0,0,0,DEFAULT_CHARSET,0,0,0,0,L"Microsoft YaHei UI");
    alertFont=CreateFont(-scale(11),0,0,0,600,0,0,0,DEFAULT_CHARSET,0,0,NONANTIALIASED_QUALITY,0,L"Microsoft YaHei UI");
    wstring saved=readValue(settings,L"Networks");
    names=parse(saved);
    statusLabel=control(L"STATIC",L"",SS_ENDELLIPSIS|SS_NOPREFIX,20,16,360,24);
    control(L"STATIC",L"热点名称（每行一个，区分大小写）",0,20,54,360,24);
    editor=control(L"EDIT",saved.c_str(),WS_BORDER|WS_TABSTOP|ES_MULTILINE|
        ES_WANTRETURN|WS_VSCROLL|ES_AUTOVSCROLL,20,82,360,166,20);
    startup=control(L"BUTTON",L"登录 Windows 时启动",BS_AUTOCHECKBOX|WS_TABSTOP,20,268,200,32,21);
    DWORD bytes=0;
    bool first=RegGetValue(HKEY_CURRENT_USER,settings,L"Networks",RRF_RT_REG_SZ,
                           nullptr,nullptr,&bytes)==ERROR_FILE_NOT_FOUND;
    if (first || !readValue(runKey,app).empty())
        SendMessage(startup,BM_SETCHECK,BST_CHECKED,0);
    control(L"BUTTON",L"保存并隐藏",BS_DEFPUSHBUTTON|WS_TABSTOP,254,266,126,36,IDOK);
    taskbarCreated=RegisterWindowMessage(L"TaskbarCreated");
    tray.cbSize=sizeof(tray);
    tray.hWnd=mainWnd;
    tray.uID=1;
    tray.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
    tray.hIcon=wc.hIcon;
    tray.uCallbackMessage=trayEvent;
    lstrcpy(tray.szTip,title);
    if (!Shell_NotifyIcon(NIM_ADD,&tray)) return 2;
    refresh();
    if (strstr(GetCommandLineA()," --test") != nullptr) {
        DOT11_SSID sample{4,{'T','e','s','t'}};
        Shell_NotifyIcon(NIM_DELETE,&tray);
        flash();
        UpdateWindow(overlay);
        return !(IsWindowVisible(overlay) && decode(sample)==L"Test" &&
            parse(L"手机\r\n\r\nTest")==std::vector<wstring>{L"手机",L"Test"});
    }
    SetTimer(mainWnd,1,3000,nullptr);
    if (first)
        showSettings();
    MSG msg{};
    while (GetMessage(&msg,nullptr,0,0)>0) {
        if (!IsDialogMessage(mainWnd,&msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }
    return 0;
}
