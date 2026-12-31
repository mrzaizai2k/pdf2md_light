// PDF sang Markdown - giao dien Win32 thuan, chay tu Windows 7
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <string>
#include <vector>
#include "core.h"
using namespace std;
enum { B_PICK=101,B_OPEN,B_DIR, WM_PROG=WM_APP+1, WM_DONE, WM_NEXT };
static HWND W,bPick,bOpen,bDir,bar,st,hint; static HFONT f1,f2; static int dpi=96;
static vector<wstring> Q; static size_t qi; static bool busy; static volatile LONG stop_; static wstring lastOut,report; static int okc;
static int S(int v){return MulDiv(v,dpi,96);}
static string u8(const wstring&w){ int n=WideCharToMultiByte(CP_UTF8,0,w.c_str(),(int)w.size(),0,0,0,0); string s(n,0); if(n) WideCharToMultiByte(CP_UTF8,0,w.c_str(),(int)w.size(),&s[0],n,0,0); return s; }
static wstring u16(const string&s){ int n=MultiByteToWideChar(CP_UTF8,0,s.data(),(int)s.size(),0,0); wstring w(n,0); if(n) MultiByteToWideChar(CP_UTF8,0,s.data(),(int)s.size(),&w[0],n); return w; }
static wstring nm(const wstring&p){ size_t i=p.find_last_of(L"\\/"); return i==wstring::npos?p:p.substr(i+1); }
static bool exists(const wstring&p){ return GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES; }
struct Job { wstring pdf,md; Result r; };
static bool prog(void*,int d,int t){ PostMessageW(W,WM_PROG,d*1000/t,0); return !stop_; }
static string nfc(const string&s){ // gop dau tieng Viet
	typedef int (WINAPI*NS)(int,LPCWSTR,int,LPWSTR,int); static NS fn; static bool tried;
	if(!tried){ tried=true; HMODULE m=LoadLibraryW(L"normaliz.dll"); if(m) fn=(NS)(void*)GetProcAddress(m,"NormalizeString"); }
	bool need=false; for(size_t i=0;i+1<s.size();i++) if((unsigned char)s[i]==0xCC||(unsigned char)s[i]==0xCD){need=true;break;}
	if(!need||!fn) return s; wstring w=u16(s); int n=fn(1,w.c_str(),(int)w.size(),0,0); if(n<=0) return s; wstring o(n,0); n=fn(1,w.c_str(),(int)w.size(),&o[0],n); if(n<=0) return s; o.resize(n); return u8(o); }
static DWORD WINAPI work(void*a){ Job*j=(Job*)a; string out;
	try { j->r=pdf_to_markdown(u8(j->pdf).c_str(),out,prog,0);
		if(j->r.code==R_OK_){ out=nfc(out); string c; c.reserve(out.size()+out.size()/30); for(char ch:out){ if(ch=='\n') c+='\r'; c+=ch; }
			wstring tmp=j->md+L".tmp"; HANDLE h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,0,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,0); DWORD w=0;
			bool ok=h!=INVALID_HANDLE_VALUE&&WriteFile(h,c.data(),(DWORD)c.size(),&w,0)&&w==c.size(); if(h!=INVALID_HANDLE_VALUE&&!CloseHandle(h)) ok=false;
			if(ok) ok=MoveFileExW(tmp.c_str(),j->md.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_COPY_ALLOWED)!=0;
			if(!ok){ if(h!=INVALID_HANDLE_VALUE) DeleteFileW(tmp.c_str()); j->r.code=R_WRITE; } }
	} catch(...) { j->r.code=R_OPEN; }
	PostMessageW(W,WM_DONE,0,(LPARAM)j); return 0; }
static void status(const wstring&s){ wstring o; for(wchar_t c:s){ if(c==L'\n') o+=L'\r'; o+=c; } SetWindowTextW(st,o.c_str()); }
static void next(){
	while(qi<Q.size()){
		wstring p=Q[qi]; wstring n=nm(p); size_t d=p.rfind(L'.'); wstring base=(n.find(L'.')!=wstring::npos)?p.substr(0,d):p; wstring md=base+L".md";
		if(exists(md)){
			int a=MessageBoxW(W,(L"Đã có sẵn file:\n"+nm(md)+L"\n\nBấm Yes để ghi đè.\nBấm No để giữ file cũ và lưu thành file mới có thêm số.").c_str(),L"File đã tồn tại",MB_YESNOCANCEL|MB_ICONQUESTION);
			if(a==IDCANCEL){ report+=L"• "+n+L": đã bỏ qua\n"; qi++; continue; }
			if(a==IDNO) for(int i=1;;i++){ md=base+L" ("+to_wstring(i)+L").md"; if(!exists(md)) break; } }
		Job*j=new Job{p,md,{}}; status(L"Đang chuyển: "+n+(Q.size()>1?L"  ("+to_wstring(qi+1)+L"/"+to_wstring(Q.size())+L")":L"")); SendMessageW(bar,PBM_SETPOS,0,0);
		HANDLE h=CreateThread(0,4u<<20,work,j,0,0); if(h){CloseHandle(h);return;} delete j; report+=L"• "+n+L": máy không đủ bộ nhớ\n"; qi++; }
	busy=false; EnableWindow(bPick,TRUE); SendMessageW(bar,PBM_SETPOS,okc?1000:0,0); EnableWindow(bOpen,okc>0); EnableWindow(bDir,okc>0);
	ShowScrollBar(st,SB_VERT,Q.size()>1); status(report); }
static void start(const vector<wstring>&f){ if(busy||f.empty()) return; Q=f; qi=0; okc=0; report=L""; busy=true; stop_=0; EnableWindow(bPick,FALSE);EnableWindow(bOpen,FALSE);EnableWindow(bDir,FALSE); PostMessageW(W,WM_NEXT,0,0); }
static void pick(){ static wchar_t b[65536]; b[0]=0; OPENFILENAMEW o; ZeroMemory(&o,sizeof o); o.lStructSize=sizeof o; o.hwndOwner=W; o.lpstrFilter=L"File PDF (*.pdf)\0*.pdf\0"; o.lpstrFile=b; o.nMaxFile=65536; o.lpstrTitle=L"Chọn file PDF"; o.Flags=OFN_EXPLORER|OFN_FILEMUSTEXIST|OFN_ALLOWMULTISELECT|OFN_HIDEREADONLY|OFN_NOCHANGEDIR;
	if(!GetOpenFileNameW(&o)){ if(CommDlgExtendedError()) MessageBoxW(W,L"Chọn quá nhiều file một lúc, hãy chọn ít hơn.",L"PDF sang Markdown",MB_ICONWARNING); return; }
	vector<wstring> v; wstring d=b; wchar_t*p=b+d.size()+1; if(!*p) v.push_back(d); else for(;*p;p+=wcslen(p)+1) v.push_back(d+(d.back()==L'\\'?L"":L"\\")+p); start(v); }
static void done(Job*j){ Result&r=j->r; wstring n=nm(j->pdf),m; 
	switch(r.code){
	case R_OK_: okc++; lastOut=j->md; m=L"XONG. Đã lưu: "+nm(j->md)+L"\n    "+to_wstring(r.pages)+L" trang, "+to_wstring(r.tables)+L" bảng."; 
		if(r.scanned) m+=L" Có "+to_wstring(r.scanned)+L" trang là ảnh scan, không lấy được chữ."; if(r.failed) m+=L" Có "+to_wstring(r.failed)+L" trang bị lỗi."; if(r.garbled) m+=L" Font trong PDF bị lỗi, chữ có thể sai."; break;
	case R_SCAN: m=L"LỖI – "+n+L": đây là PDF scan (ảnh chụp) hoặc không có chữ, phần mềm này không đọc được."; break;
	case R_PASSWORD: m=L"LỖI – "+n+L": file có mật khẩu, hãy gỡ mật khẩu trước."; break;
	case R_WRITE: m=L"LỖI – "+n+L": không ghi được file .md. Hãy đóng file .md đang mở, hoặc chép PDF ra Desktop rồi thử lại."; break;
	default: m=L"LỖI – "+n+L": không mở được, file hỏng hoặc không phải PDF."; }
	report+=m+L"\n"; delete j; qi++; next(); }
static HWND mk(const wchar_t*c,const wchar_t*t,DWORD s,int x,int y,int w,int h,int id,HFONT f){ HWND k=CreateWindowExW(0,c,t,WS_CHILD|WS_VISIBLE|s,S(x),S(y),S(w),S(h),W,(HMENU)(INT_PTR)id,GetModuleHandleW(0),0); SendMessageW(k,WM_SETFONT,(WPARAM)f,1); return k; }
static LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){ switch(m){
	case WM_COMMAND: if(LOWORD(w)==B_PICK) pick(); else if(LOWORD(w)==B_OPEN){ if((INT_PTR)ShellExecuteW(h,L"open",lastOut.c_str(),0,0,SW_SHOW)<=32) ShellExecuteW(h,0,L"notepad.exe",(L"\""+lastOut+L"\"").c_str(),0,SW_SHOW); }
		else if(LOWORD(w)==B_DIR) ShellExecuteW(h,0,L"explorer.exe",(L"/select,\""+lastOut+L"\"").c_str(),0,SW_SHOW); return 0;
	case WM_DROPFILES:{ HDROP d=(HDROP)w; vector<wstring> v; UINT n=DragQueryFileW(d,~0u,0,0); for(UINT i=0;i<n;i++){ UINT k=DragQueryFileW(d,i,0,0); wstring s(k+1,0); DragQueryFileW(d,i,&s[0],k+1); s.resize(k); if(s.size()>4&&!lstrcmpiW(s.c_str()+s.size()-4,L".pdf")) v.push_back(s); } DragFinish(d); if(v.empty()){ if(!busy) status(L"Hãy kéo thả file có đuôi .pdf"); } else start(v); return 0; }
	case WM_PROG: SendMessageW(bar,PBM_SETPOS,w,0); return 0;
	case WM_DONE: done((Job*)l); return 0;
	case WM_NEXT: next(); return 0;
	case WM_CTLCOLORSTATIC: SetBkColor((HDC)w,RGB(255,255,255)); if((HWND)l==hint) SetTextColor((HDC)w,RGB(110,110,110)); return (LRESULT)GetStockObject(WHITE_BRUSH);
	case WM_CLOSE: if(busy&&MessageBoxW(h,L"Đang chuyển file. Thoát luôn?",L"PDF sang Markdown",MB_YESNO|MB_ICONQUESTION)!=IDYES) return 0; stop_=1; DestroyWindow(h); return 0;
	case WM_DESTROY: PostQuitMessage(0); return 0; }
	return DefWindowProcW(h,m,w,l); }
int WINAPI WinMain(HINSTANCE hi,HINSTANCE,LPSTR,int show){
	INITCOMMONCONTROLSEX ic={sizeof ic,ICC_PROGRESS_CLASS|ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic);
	HDC dc=GetDC(0); dpi=GetDeviceCaps(dc,LOGPIXELSX); ReleaseDC(0,dc);
	f1=CreateFontW(-S(22),0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI"); f2=CreateFontW(-S(15),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
	WNDCLASSEXW c; ZeroMemory(&c,sizeof c); c.cbSize=sizeof c; c.lpfnWndProc=proc; c.hInstance=hi; c.hCursor=LoadCursor(0,IDC_ARROW); c.hbrBackground=(HBRUSH)GetStockObject(WHITE_BRUSH); c.lpszClassName=L"PdfMd"; c.hIcon=c.hIconSm=LoadIconW(hi,MAKEINTRESOURCEW(1)); RegisterClassExW(&c);
	RECT r={0,0,S(540),S(330)}; DWORD sty=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX; AdjustWindowRect(&r,sty,0); int ww=r.right-r.left,hh=r.bottom-r.top;
	W=CreateWindowExW(WS_EX_ACCEPTFILES,L"PdfMd",L"PDF sang Markdown",sty|WS_CLIPCHILDREN,(GetSystemMetrics(SM_CXSCREEN)-ww)/2,(GetSystemMetrics(SM_CYSCREEN)-hh)/2,ww,hh,0,0,hi,0);
	bPick=mk(L"BUTTON",L"Chọn file PDF…",WS_TABSTOP|BS_DEFPUSHBUTTON,30,24,480,70,B_PICK,f1);
	hint=mk(L"STATIC",L"hoặc kéo thả file PDF vào cửa sổ này. File .md sẽ nằm cạnh file PDF.",SS_CENTER,30,102,480,24,0,f2);
	bar=mk(PROGRESS_CLASSW,L"",0,30,136,480,16,0,f2); SendMessageW(bar,PBM_SETRANGE32,0,1000);
	st=mk(L"EDIT",L"Sẵn sàng.",ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,30,164,480,104,0,f2);
	bOpen=mk(L"BUTTON",L"Mở file Markdown",WS_TABSTOP|WS_DISABLED,30,280,234,36,B_OPEN,f2); bDir=mk(L"BUTTON",L"Mở thư mục chứa file",WS_TABSTOP|WS_DISABLED,276,280,234,36,B_DIR,f2);
	ShowWindow(W,show); SetFocus(bPick);
	int n; wchar_t**a=CommandLineToArgvW(GetCommandLineW(),&n); vector<wstring> v; for(int i=1;a&&i<n;i++){ wchar_t full[32768]; if(GetFullPathNameW(a[i],32768,full,0)) v.push_back(full); } start(v);
	MSG m; while(GetMessageW(&m,0,0,0)>0) if(!IsDialogMessageW(W,&m)){ TranslateMessage(&m); DispatchMessageW(&m); }
	ExitProcess(0); }
