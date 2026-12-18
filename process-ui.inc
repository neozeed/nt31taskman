/* Included by ntperf3x.c: classic owner-drawn listbox and tab strip, no COMCTL32. */
#define ID_TAB 200
#define TAB_CLASS "NTPerfTabs"
#define TAB_TOP 8
#define TAB_OFFSET 2
#define TAB_CORNER 2
#define TAB_PAD_X 6
#define TAB_PAD_Y 3
#define ID_ENDPROCESS 203
#define ID_LIST 204
#define ID_PRIORITY 205
#define ID_COLUMN 210
#define ID_SHOWCOLUMN 230
#define TABS 3

#ifndef BF_LEFT
#define BF_LEFT 0x0001
#define BF_TOP 0x0002
#define BF_RIGHT 0x0004
#define BF_BOTTOM 0x0008
#define BF_DIAGONAL 0x0010
#define BF_RECT (BF_LEFT | BF_TOP | BF_RIGHT | BF_BOTTOM)
#define BF_DIAGONAL_ENDBOTTOMRIGHT (BF_DIAGONAL | BF_BOTTOM | BF_RIGHT)
#define BF_DIAGONAL_ENDTOPRIGHT (BF_DIAGONAL | BF_TOP | BF_RIGHT)
#endif

enum { TAB_APPS, TAB_PROCESSES, TAB_PERFORMANCE };
enum { COL_NAME, COL_PID, COL_CPU, COL_TIME, COL_MEM, COL_MEMDELTA, COL_PEAK, COL_FAULTS,
       COL_FAULTDELTA, COL_VM, COL_COMMIT, COL_PAGED, COL_NONPAGED, COL_PRIORITY,
       COL_HANDLES, COL_THREADS, COLUMNS };
static HWND processList, endButton, tabBar, headers[COLUMNS];
static HMENU processMenu;
static const char *tabNames[TABS]={"Applications","Processes","Performance"};
static const char *columnNames[COLUMNS]={
    "Image Name", "PID", "CPU", "CPU Time", "Mem Usage", "Mem Delta", "Peak Mem", "Page Faults",
    "PF Delta", "VM Size", "Commit", "Paged Pool", "NP Pool", "Base Pri", "Handles", "Threads"
};
static int columnWidths[COLUMNS]={170,48,42,78,78,70,78,74,60,78,78,70,62,78,58,55};
static int columnShown[COLUMNS]={1,1,1,1,1,0,0,0,0,1,0,0,0,0,0,1};
static const char *priorityNames[6]={"Idle","Normal","High","Realtime","Below Normal","Above Normal"};
static RECT tabRects[TABS];
static int tabHeight, tabBorderTop;
static int activeTab=TAB_PROCESSES, sortColumn=COL_NAME, sortDescending=0, processBusy=0;
static int rowHeight=18;
typedef struct {
    PROCDATA data; char name[260];
    int cpu, hasDelta, hasHandles;
    NP_SSIZE memDelta;
    LONG faultDelta;
} PROCESSROW;
static PROCESSROW *processRows;
static DWORD processCount, processTick;
static int processBaseline;
static void updateProcessControls(void);
static void layoutProcessControls(void);
static void takeSample(void);

static int protectedProcess(const PROCESSROW *p)
{
    static const char *names[]={"System","System Process","System Idle Process",
        "Idle","smss.exe","csrss.exe","winlogon.exe","lsass.exe","services.exe"};
    int i;
    if (!p->data.pid || ((version&65535)==0x0a03 && p->data.pid==2) ||
        p->data.pid==GetCurrentProcessId() ||
        (!p->data.created.low && !p->data.created.high)) return 1;
    for (i=0; i<(int)(sizeof(names)/sizeof(names[0])); ++i)
        if (!lstrcmpiA(p->name,names[i])) return 1;
    return 0;
}
/* Base priority to a priorityNames index, as NT 4 Task Manager does: idle 4,
 * normal 7-9, high 13, realtime 24. Windows 2000 adds below normal 6 and
 * above normal 10, which the Set Priority menu does not offer. */
static int priorityLevel(NP_U32 priority)
{
    int classes2000=LOBYTE(LOWORD(version))>=5;
    if (priority<=4) return 0;
    if (classes2000 && priority<=6) return 4;
    if (priority<=9) return 1;
    if (classes2000 && priority<=11) return 5;
    return priority<16 ? 2 : 3;
}
static DWORD cpuSeconds(const PROCDATA *p)
{
    return (DWORD)(processTime(p)/10000000.0);
}
static void kilobytes(char *buffer, NP_SIZE value)
{
    formatSize(buffer,value); lstrcatA(buffer," K");
}
static void signedKilobytes(char *buffer, NP_SSIZE value)
{
    if (value<0) *buffer++='-';
    kilobytes(buffer,value<0 ? (NP_SIZE)0-(NP_SIZE)value : (NP_SIZE)value);
}
static void cellText(const PROCESSROW *p, int column, char *buffer)
{
    const PROCDATA *d=&p->data;
    DWORD seconds;
    switch (column) {
    case COL_NAME: lstrcpyA(buffer,p->name); return;
    case COL_PID: wsprintfA(buffer,"%lu",(DWORD)d->pid); return;
    case COL_CPU: if (p->cpu<0) break; wsprintfA(buffer,"%d",p->cpu); return;
    case COL_TIME:
        seconds=cpuSeconds(d);
        wsprintfA(buffer,"%lu:%02lu:%02lu",seconds/3600,(seconds/60)%60,seconds%60);
        return;
    case COL_MEM: kilobytes(buffer,d->workingKB); return;
    case COL_MEMDELTA: if (!p->hasDelta) break; signedKilobytes(buffer,p->memDelta); return;
    case COL_PEAK: kilobytes(buffer,d->peakKB); return;
    case COL_FAULTS: wsprintfA(buffer,"%lu",(DWORD)d->faults); return;
    case COL_FAULTDELTA: if (!p->hasDelta) break; wsprintfA(buffer,"%ld",p->faultDelta); return;
    case COL_VM: kilobytes(buffer,d->virtualKB); return;
    case COL_COMMIT: kilobytes(buffer,d->commitKB); return;
    case COL_PAGED: kilobytes(buffer,d->pagedKB); return;
    case COL_NONPAGED: kilobytes(buffer,d->nonpagedKB); return;
    case COL_PRIORITY: lstrcpyA(buffer,priorityNames[priorityLevel(d->priority)]); return;
    case COL_HANDLES: if (!p->hasHandles) break; wsprintfA(buffer,"%lu",(DWORD)d->handles); return;
    case COL_THREADS: wsprintfA(buffer,"%lu",(DWORD)d->threads); return;
    }
    lstrcpyA(buffer,"--");
}
static double cellValue(const PROCESSROW *p, int column)
{
    const PROCDATA *d=&p->data;
    switch (column) {
    case COL_PID: return d->pid;
    case COL_CPU: return p->cpu;
    case COL_TIME: return processTime(d);
    case COL_MEM: return d->workingKB;
    case COL_MEMDELTA: return (double)p->memDelta;
    case COL_PEAK: return d->peakKB;
    case COL_FAULTS: return d->faults;
    case COL_FAULTDELTA: return p->faultDelta;
    case COL_VM: return d->virtualKB;
    case COL_COMMIT: return d->commitKB;
    case COL_PAGED: return d->pagedKB;
    case COL_NONPAGED: return d->nonpagedKB;
    case COL_PRIORITY: return d->priority;
    case COL_HANDLES: return d->handles;
    case COL_THREADS: return d->threads;
    }
    return 0.0;
}
static int rowCompare(const PROCESSROW *a, const PROCESSROW *b)
{
    int result;
    double x,y;
    if (sortColumn==COL_NAME) result=lstrcmpiA(a->name,b->name);
    else {
        x=cellValue(a,sortColumn); y=cellValue(b,sortColumn);
        result=x<y ? -1 : (x>y ? 1 : 0);
    }
    if (sortDescending) result=-result;
    if (!result) result=a->data.pid<b->data.pid ? -1 : (a->data.pid>b->data.pid ? 1 : 0);
    return result;
}
static void sortRows(void)
{
    DWORD i,j;
    PROCESSROW value;
    for (i=1;i<processCount;++i) {
        value=processRows[i]; j=i;
        while (j && rowCompare(&value,&processRows[j-1])<0) {
            processRows[j]=processRows[j-1]; --j;
        }
        processRows[j]=value;
    }
}
static int rowChanged(const PROCESSROW *a, const PROCESSROW *b)
{
    char x[300], y[300];
    int i;
    if (!sameProcess(&a->data,&b->data)) return 1;
    for (i=0;i<COLUMNS;++i) {
        if (!columnShown[i]) continue;
        cellText(a,i,x); cellText(b,i,y);
        if (lstrcmpA(x,y)) return 1;
    }
    return 0;
}
/* No reset: it erased the whole list every tick. Add/delete erase only their rows;
 * UpdateWindow flushes that so changed rows repaint without erase. */
static void populateList(const PROCDATA *selected, const PROCESSROW *old, DWORD oldCount)
{
    DWORD i;
    int items, selection, top;
    RECT r;
    if (!processList) return;
    items=(int)SendMessageA(processList,LB_GETCOUNT,0,0);
    for (;items<(int)processCount;++items)
        if (SendMessageA(processList,LB_ADDSTRING,0,0)<0) break;
    while (items>(int)processCount) SendMessageA(processList,LB_DELETESTRING,(WPARAM)--items,0);
    selection=-1;
    for (i=0;selected && i<processCount;++i)
        if (sameProcess(selected,&processRows[i].data)) { selection=(int)i; break; }
    if ((int)SendMessageA(processList,LB_GETCURSEL,0,0)!=selection) {
        top=(int)SendMessageA(processList,LB_GETTOPINDEX,0,0);
        SendMessageA(processList,LB_SETCURSEL,(WPARAM)selection,0);
        SendMessageA(processList,LB_SETTOPINDEX,(WPARAM)top,0);
    }
    UpdateWindow(processList);
    for (i=0;i<processCount;++i) {
        if (i<oldCount && !rowChanged(&processRows[i],&old[i])) continue;
        if (SendMessageA(processList,LB_GETITEMRECT,(WPARAM)i,(LPARAM)&r)!=LB_ERR)
            InvalidateRect(processList,&r,FALSE);
    }
    updateProcessControls();
}
static const PROCESSROW *previousRow(const PROCDATA *p)
{
    DWORD i;
    for (i=0;i<processCount;++i) if (sameProcess(p,&processRows[i].data)) return &processRows[i];
    return NULL;
}
static void collectProcesses(const PROCDATA *data, DWORD count)
{
    DWORD i, now, elapsed, oldCount;
    PROCESSROW *rows, *oldRows;
    const PROCESSROW *old;
    PROCDATA selected;
    int selection, haveSelection;
    double userDelta,kernelDelta;
    rows=(PROCESSROW *)GlobalAlloc(GMEM_FIXED,count*sizeof(PROCESSROW));
    if (!rows) goto malformed;
    now=GetTickCount(); elapsed=now-processTick;
    selection=processList ? (int)SendMessageA(processList,LB_GETCURSEL,0,0) : -1;
    haveSelection=selection>=0 && (DWORD)selection<processCount;
    if (haveSelection) selected=processRows[selection].data;
    sample.threads=sample.handles=0;
    for (i=0;i<count;++i) {
        rows[i].data=data[i];
        rows[i].cpu=BAD;
        rows[i].hasDelta=0; rows[i].memDelta=rows[i].faultDelta=0;
        rows[i].hasHandles=sample.handleStatus>=0;
        lstrcpyA(rows[i].name,data[i].name);
        if (!rows[i].name[0]) {
            if (!rows[i].data.pid) lstrcpyA(rows[i].name,"System Idle Process");
            else wsprintfA(rows[i].name,"Process %lu",(DWORD)rows[i].data.pid);
        }
        sample.threads+=rows[i].data.threads;
        sample.handles+=rows[i].data.handles;
        old=processBaseline ? previousRow(&rows[i].data) : NULL;
        if (!old) continue;
        rows[i].hasDelta=1;
        rows[i].memDelta=(NP_SSIZE)(rows[i].data.workingKB-old->data.workingKB);
        rows[i].faultDelta=(LONG)(rows[i].data.faults-old->data.faults);
        if (!elapsed || sample.cpuStatus<0 || !sysInfo.dwNumberOfProcessors) continue;
        userDelta=timeDelta(rows[i].data.user,old->data.user);
        kernelDelta=timeDelta(rows[i].data.kernel,old->data.kernel);
        if (userDelta>=0.0 && kernelDelta>=0.0)
            rows[i].cpu=percentage(userDelta+kernelDelta,
                (double)elapsed*10000.0*(double)sysInfo.dwNumberOfProcessors);
    }
    oldRows=processRows; oldCount=processCount;
    processRows=rows; processCount=count;
    processTick=now; processBaseline=1;
    sample.processes=count; sample.totalsValid=1;
    sample.handlesValid=sample.handleStatus>=0;
    sortRows();
    populateList(haveSelection?&selected:NULL,oldRows,oldCount);
    if (oldRows) GlobalFree((HGLOBAL)oldRows);
    return;
malformed:
    sample.processStatus=(LONG)0xc000000dL;
    sample.totalsValid=0; processBaseline=0;
    updateProcessControls();
}
static const PROCESSROW *selectedRow(void)
{
    int selection;
    if (!processList || !sample.totalsValid) return NULL;
    selection=(int)SendMessageA(processList,LB_GETCURSEL,0,0);
    return selection>=0 && (DWORD)selection<processCount ? &processRows[selection] : NULL;
}
/* Target of End Process and Set Priority: a selected, unprotected row. */
static const PROCESSROW *actionRow(void)
{
    const PROCESSROW *p=activeTab==TAB_PROCESSES && !processBusy ? selectedRow() : NULL;
    return p && !protectedProcess(p) ? p : NULL;
}
static void updateProcessControls(void)
{
    const PROCESSROW *p=selectedRow();
    if (endButton) EnableWindow(endButton,p && !protectedProcess(p));
}
static void updateProcessMenu(void)
{
    const PROCESSROW *p=actionRow();
    UINT state=MF_BYCOMMAND|(p ? MF_ENABLED : MF_GRAYED);
    int i, level;
    level=p ? priorityLevel(p->data.priority) : -1;
    EnableMenuItem(processMenu,ID_ENDPROCESS,state);
    for (i=0;i<3;++i) {
        EnableMenuItem(processMenu,ID_PRIORITY+i,state);
        CheckMenuItem(processMenu,ID_PRIORITY+i,MF_BYCOMMAND|(i==level ? MF_CHECKED : MF_UNCHECKED));
    }
}
static void layoutProcessControls(void)
{
    RECT r;
    int i,x,w,right;
    if (!processList) return;
    GetClientRect(mainWindow,&r);
    if (tabBar) MoveWindow(tabBar,0,0,r.right,tabBorderTop+2,TRUE);
    right=r.right-14-GetSystemMetrics(SM_CXVSCROLL);
    w=right-12;
    for (i=1;i<COLUMNS;++i) if (columnShown[i]) w-=columnWidths[i];
    columnWidths[0]=w<55 ? 55 : w;
    /* Headers past the list edge are cut or hidden; widen the window to see them. */
    for (i=0,x=12;i<COLUMNS;++i) {
        w=columnShown[i] && x<right ? columnWidths[i] : 0;
        if (x+w>right) w=right-x;
        ShowWindow(headers[i],activeTab==TAB_PROCESSES && w>0 ? SW_SHOW : SW_HIDE);
        if (w>0) MoveWindow(headers[i],x,contentTop,w,22,TRUE);
        if (columnShown[i]) x+=columnWidths[i];
    }
    MoveWindow(processList,12,contentTop+22,r.right-24,r.bottom-contentTop-90,TRUE);
    MoveWindow(endButton,r.right-125,r.bottom-58,113,25,TRUE);
}
static void setTab(int tab)
{
    activeTab=tab;
    ShowWindow(processList,tab==TAB_PROCESSES?SW_SHOW:SW_HIDE);
    ShowWindow(endButton,tab==TAB_PROCESSES?SW_SHOW:SW_HIDE);
    layoutProcessControls();
    showAppControls(tab==TAB_APPS);
    InvalidateRect(mainWindow,NULL,FALSE);
    if (tabBar) InvalidateRect(tabBar,NULL,FALSE);
    SetFocus(tab==TAB_APPS ? appList : tab==TAB_PROCESSES ? processList : tabBar);
}
static void drawProcessItem(const DRAWITEMSTRUCT *d)
{
    PROCESSROW *p;
    RECT cell, focus;
    HFONT old;
    COLORREF bg,fg;
    char buffer[300];
    int i,x;
    if (d->itemID==(UINT)-1 || d->itemID>=processCount) return;
    p=&processRows[d->itemID];
    bg=GetSysColor((d->itemState&ODS_SELECTED)?COLOR_HIGHLIGHT:COLOR_WINDOW);
    fg=GetSysColor((d->itemState&ODS_SELECTED)?COLOR_HIGHLIGHTTEXT:COLOR_WINDOWTEXT);
    SetBkColor(d->hDC,bg); SetTextColor(d->hDC,fg);
    ExtTextOutA(d->hDC,0,0,ETO_OPAQUE,&d->rcItem,"",0,NULL);
    old=(HFONT)SelectObject(d->hDC,uiFont);
    SetBkMode(d->hDC,TRANSPARENT);
    x=d->rcItem.left;
    for(i=0;i<COLUMNS;++i) {
        if(!columnShown[i]) continue;
        cellText(p,i,buffer);
        SetRect(&cell,x+4,d->rcItem.top,x+columnWidths[i]-4,d->rcItem.bottom);
        DrawTextA(d->hDC,buffer,-1,&cell,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX|(i?DT_RIGHT:DT_LEFT));
        x+=columnWidths[i];
    }
    if(d->itemState&ODS_FOCUS) { focus=d->rcItem; DrawFocusRect(d->hDC,&focus); }
    SelectObject(d->hDC,old);
}
/* Classic comctl32 tab geometry and painting without COMCTL32. The tab strip
 * fills the top of the client, its selected tab merges into the page border. */
static void measureTabs(void)
{
    HDC dc;
    HFONT old;
    TEXTMETRICA tm;
    SIZE size;
    int i,x,w,minWidth;
    dc=GetDC(mainWindow);
    old=(HFONT)SelectObject(dc,uiFont);
    GetTextMetricsA(dc,&tm);
    tabHeight=tm.tmHeight+2+TAB_PAD_Y;
    tabBorderTop=TAB_TOP+TAB_OFFSET+tabHeight;
    contentTop=tabBorderTop+8;
    minWidth=tm.tmAveCharWidth*6+TAB_PAD_X*2;
    if (minWidth<54) minWidth=54;
    x=TAB_OFFSET;
    for (i=0;i<TABS;++i) {
        GetTextExtentPointA(dc,tabNames[i],lstrlenA(tabNames[i]),&size);
        w=size.cx+TAB_PAD_X*2;
        if (w<minWidth) w=minWidth;
        SetRect(&tabRects[i],x,TAB_TOP+TAB_OFFSET,x+w,TAB_TOP+TAB_OFFSET+tabHeight);
        x+=w;
    }
    SelectObject(dc,old);
    ReleaseDC(mainWindow,dc);
}
static void fillColor(HDC dc, const RECT *r, COLORREF color)
{
    HBRUSH brush;
    brush=CreateSolidBrush(color);
    FillRect(dc,r,brush);
    DeleteObject(brush);
}
static void tabLine(HDC dc, int x1, int y1, int x2, int y2, COLORREF color)
{
    HPEN pen,old;
    pen=CreatePen(PS_SOLID,1,color);
    old=(HPEN)SelectObject(dc,pen);
    MoveToEx(dc,x1,y1,NULL);
    LineTo(dc,x2,y2);
    SelectObject(dc,old);
    DeleteObject(pen);
}
/* EDGE_RAISED | BF_SOFT, drawn by hand because NT 3.1 has no DrawEdge. */
static void drawRaisedEdge(HDC dc, const RECT *rc, UINT flags)
{
    RECT fill;
    COLORREF outerLT,innerLT,outerRB,innerRB;
    innerLT=outerLT=GetSysColor(COLOR_BTNHIGHLIGHT);
    innerRB=outerRB=GetSysColor(COLOR_BTNSHADOW);
    if (flags & BF_TOP) {
        fill=*rc; fill.bottom=fill.top+1; fillColor(dc,&fill,outerLT);
    }
    if (flags & BF_LEFT) {
        fill=*rc; fill.right=fill.left+1; fillColor(dc,&fill,outerLT);
    }
    if (flags & BF_BOTTOM) {
        fill=*rc; fill.top=fill.bottom-1; fillColor(dc,&fill,outerRB);
    }
    if (flags & BF_RIGHT) {
        fill=*rc; fill.left=fill.right-1; fillColor(dc,&fill,outerRB);
    }
    if (flags & BF_TOP) {
        SetRect(&fill,rc->left,rc->top+1,rc->right,rc->top+2);
        fillColor(dc,&fill,innerLT);
    }
    if (flags & BF_LEFT) {
        SetRect(&fill,rc->left+1,rc->top,rc->left+2,rc->bottom);
        fillColor(dc,&fill,innerLT);
    }
    if (flags & BF_BOTTOM) {
        SetRect(&fill,rc->left,rc->bottom-2,rc->right,rc->bottom-1);
        fillColor(dc,&fill,innerRB);
    }
    if (flags & BF_RIGHT) {
        SetRect(&fill,rc->right-2,rc->top,rc->right-1,rc->bottom);
        fillColor(dc,&fill,innerRB);
    }
}
/* The two rounded tab-corner diagonals of DrawEdge(EDGE_RAISED|BF_SOFT). */
static void drawDiagEdge(HDC dc, const RECT *rc, UINT flags)
{
    int l,t,r,b,width,height,diam,spx,spy,epx,epy;
    COLORREF inner,outer;
    l=rc->left; t=rc->top; r=rc->right; b=rc->bottom;
    width=r-l; height=b-t;
    diam=width>height?height:width;
    if (flags & BF_BOTTOM) {
        inner=GetSysColor(COLOR_BTNSHADOW);
        outer=inner;
        epx=l-1; spx=epx+diam;
        epy=t-1; spy=epy+diam;
    } else {
        inner=GetSysColor(COLOR_BTNHIGHLIGHT);
        outer=inner;
        spx=l; epx=spx+diam;
        spy=b-1; epy=spy-diam;
    }
    tabLine(dc,spx,spy,epx,epy,outer);
    if (flags & BF_BOTTOM) tabLine(dc,spx-1,spy,epx,epy+1,inner);
    else tabLine(dc,spx+1,spy,epx,epy+1,inner);
}
static void tabCorners(HDC dc, RECT r, COLORREF face)
{
    RECT r1;
    r1.left=r.right-TAB_CORNER; r1.top=r.top;
    r1.right=r.right; r1.bottom=r1.top+TAB_CORNER+1;
    fillColor(dc,&r1,face);
    r1.top++;
    drawDiagEdge(dc,&r1,BF_DIAGONAL_ENDBOTTOMRIGHT);
    r1.left=r.left; r1.top=r.top;
    r1.right=r1.left+TAB_CORNER; r1.bottom=r1.top+TAB_CORNER+1;
    fillColor(dc,&r1,face);
    r1.top++;
    drawDiagEdge(dc,&r1,BF_DIAGONAL_ENDTOPRIGHT);
}
static void drawTabLabel(HDC dc, const RECT *interior, const char *label, int selected)
{
    SIZE size;
    int x,y,offset;
    GetTextExtentPointA(dc,label,lstrlenA(label),&size);
    x=interior->left+((interior->right-interior->left)-size.cx)/2;
    offset=((interior->bottom-interior->top)-size.cy)/2;
    if (selected) offset-=TAB_PAD_Y/2;
    else offset+=TAB_PAD_Y/2;
    if (offset<0) offset=0;
    y=interior->top+offset;
    TextOutA(dc,x,y,label,lstrlenA(label));
}
static void drawOneTab(HDC dc, int tab, int selected)
{
    RECT r,fillRect,interior,erase,focus;
    COLORREF face;
    face=GetSysColor(COLOR_BTNFACE);
    r=tabRects[tab];
    if (selected) {
        InflateRect(&r,TAB_OFFSET,0);
        r.top-=TAB_OFFSET;
        r.bottom-=1;
    }
    fillRect=r;
    r.bottom+=2;
    fillRect.bottom+=3;
    fillColor(dc,&fillRect,face);
    drawRaisedEdge(dc,&r,BF_LEFT|BF_TOP|BF_RIGHT);
    tabCorners(dc,r,face);
    if (selected) {
        interior=tabRects[tab];
        InflateRect(&interior,TAB_OFFSET,0);
        interior.top-=TAB_OFFSET;
        interior.bottom-=1;
        interior.bottom+=3;
    } else {
        interior=tabRects[tab];
        interior.bottom-=2;
        InflateRect(&interior,-2,0);
    }
    erase=interior;
    InflateRect(&erase,-2,-2);
    fillColor(dc,&erase,face);
    if (GetFocus()==tabBar && tab==activeTab) {
        focus=interior;
        InflateRect(&focus,-3,-3);
        DrawFocusRect(dc,&focus);
    }
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,GetSysColor(COLOR_BTNTEXT));
    drawTabLabel(dc,&interior,tabNames[tab],selected);
}
static void paintTabs(HDC dc, int width)
{
    RECT area,page;
    HFONT old;
    int i;
    old=(HFONT)SelectObject(dc,uiFont);
    SetRect(&area,0,0,width,tabBorderTop+2);
    fillColor(dc,&area,GetSysColor(COLOR_BTNFACE));
    for (i=0;i<TABS;++i) if (i!=activeTab) drawOneTab(dc,i,0);
    GetClientRect(GetParent(tabBar),&page);
    page.top=tabBorderTop;
    drawRaisedEdge(dc,&page,BF_RECT);
    if (activeTab>=0 && activeTab<TABS) drawOneTab(dc,activeTab,1);
    SelectObject(dc,old);
}
static int tabAt(int x, int y)
{
    RECT r;
    POINT pt;
    int i;
    pt.x=x; pt.y=y;
    if (activeTab>=0 && activeTab<TABS) {
        r=tabRects[activeTab];
        InflateRect(&r,TAB_OFFSET,0);
        r.top-=TAB_OFFSET;
        if (PtInRect(&r,pt)) return activeTab;
    }
    for (i=0;i<TABS;++i) if (PtInRect(&tabRects[i],pt)) return i;
    return -1;
}
static LRESULT CALLBACK tabProc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
{
    PAINTSTRUCT ps;
    RECT area;
    HDC dc,back;
    HBITMAP bitmap,oldBitmap;
    POINT pt;
    int tab;
    switch (message) {
    case WM_ERASEBKGND: return 1;
    case WM_GETDLGCODE: return DLGC_WANTARROWS;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(hwnd,NULL,FALSE);
        return 0;
    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        pt.x=(short)LOWORD(lp); pt.y=(short)HIWORD(lp);
        tab=tabAt(pt.x,pt.y);
        if (tab>=0)
            SendMessageA(GetParent(hwnd),WM_COMMAND,MAKEWPARAM(ID_TAB+tab,BN_CLICKED),(LPARAM)hwnd);
        return 0;
    case WM_KEYDOWN:
        tab=activeTab;
        if (wp==VK_LEFT) tab=(tab+TABS-1)%TABS;
        else if (wp==VK_RIGHT) tab=(tab+1)%TABS;
        else if (wp==VK_HOME) tab=0;
        else if (wp==VK_END) tab=TABS-1;
        else break;
        if (tab!=activeTab)
            SendMessageA(GetParent(hwnd),WM_COMMAND,MAKEWPARAM(ID_TAB+tab,BN_CLICKED),(LPARAM)hwnd);
        return 0;
    case WM_PAINT:
        dc=BeginPaint(hwnd,&ps);
        GetClientRect(hwnd,&area);
        if (area.right>0 && area.bottom>0) {
            back=CreateCompatibleDC(dc);
            bitmap=CreateCompatibleBitmap(dc,area.right,area.bottom);
            if (back && bitmap) {
                oldBitmap=(HBITMAP)SelectObject(back,bitmap);
                paintTabs(back,area.right);
                BitBlt(dc,0,0,area.right,area.bottom,back,0,0,SRCCOPY);
                SelectObject(back,oldBitmap);
            } else paintTabs(dc,area.right);
            if (bitmap) DeleteObject(bitmap);
            if (back) DeleteDC(back);
        }
        EndPaint(hwnd,&ps);
        return 0;
    }
    return DefWindowProcA(hwnd,message,wp,lp);
}
static void sortByColumn(int column)
{
    int selection,valid;
    PROCDATA selected;
    selection=(int)SendMessageA(processList,LB_GETCURSEL,0,0);
    valid=selection>=0 && (DWORD)selection<processCount;
    if(valid) selected=processRows[selection].data;
    if(sortColumn==column) sortDescending=!sortDescending;
    else { sortColumn=column; sortDescending=column>COL_PID; }
    sortRows(); populateList(valid?&selected:NULL,NULL,0);
}
static void toggleColumn(int column)
{
    columnShown[column]=!columnShown[column];
    layoutProcessControls();
    if (!columnShown[column] && column==sortColumn) sortByColumn(COL_NAME);
    else InvalidateRect(processList,NULL,TRUE);
}
/* Opens the selected process and checks its creation time, so a reused PID
 * never receives the action. */
static HANDLE openTarget(const PROCESSROW *target, DWORD access, const char *title)
{
    HANDLE handle;
    FILETIME created,exited,kernel,user;
    char prompt[600];
    DWORD error;
    handle=OpenProcess(access|PROCESS_QUERY_INFORMATION,FALSE,target->data.pid);
    if (!handle) {
        error=GetLastError();
        wsprintfA(prompt,"Cannot open %s (PID %lu).\nWindows error %lu.",target->name,(DWORD)target->data.pid,error);
        MessageBoxA(mainWindow,prompt,title,MB_OK|MB_ICONEXCLAMATION);
        return NULL;
    }
    if(!GetProcessTimes(handle,&created,&exited,&kernel,&user)) {
        error=GetLastError();
        wsprintfA(prompt,"Cannot verify the selected process.\nWindows error %lu. Nothing was changed.",error);
        MessageBoxA(mainWindow,prompt,title,MB_OK|MB_ICONEXCLAMATION);
    } else if(created.dwLowDateTime!=target->data.created.low ||
              created.dwHighDateTime!=target->data.created.high) {
        MessageBoxA(mainWindow,"The selected process has exited and its PID was reused.\nNothing was changed.",title,MB_OK|MB_ICONEXCLAMATION);
    } else return handle;
    CloseHandle(handle);
    return NULL;
}
static void endSelectedProcess(void)
{
    PROCESSROW target;
    const PROCESSROW *p=actionRow();
    HANDLE handle;
    char prompt[600];
    DWORD error;
    if (!p) return;
    /* Snapshot selection and hold an object handle across the modal dialog. */
    target=*p; processBusy=1;
    handle=openTarget(&target,PROCESS_TERMINATE,"End Process");
    if (handle) {
        wsprintfA(prompt,"End %s (PID %lu)?\n\nThe process will be terminated immediately.\nUnsaved work in that process will be lost.",target.name,(DWORD)target.data.pid);
        if(MessageBoxA(mainWindow,prompt,"End Process",MB_YESNO|MB_ICONEXCLAMATION|MB_DEFBUTTON2)==IDYES &&
           !TerminateProcess(handle,1)) {
            error=GetLastError();
            wsprintfA(prompt,"The process could not be terminated.\nWindows error %lu.",error);
            MessageBoxA(mainWindow,prompt,"End Process",MB_OK|MB_ICONEXCLAMATION);
        }
        CloseHandle(handle);
    }
    processBusy=0;
    takeSample();
}
static void setSelectedPriority(int level)
{
    static const DWORD classes[3]={IDLE_PRIORITY_CLASS,NORMAL_PRIORITY_CLASS,HIGH_PRIORITY_CLASS};
    PROCESSROW target;
    const PROCESSROW *p=actionRow();
    HANDLE handle;
    char prompt[600];
    DWORD error;
    if (!p) return;
    target=*p; processBusy=1;
    handle=openTarget(&target,PROCESS_SET_INFORMATION,"Set Priority");
    if (handle && !SetPriorityClass(handle,classes[level])) {
        error=GetLastError();
        wsprintfA(prompt,"Cannot change the priority of %s (PID %lu).\nWindows error %lu.",target.name,(DWORD)target.data.pid,error);
        MessageBoxA(mainWindow,prompt,"Set Priority",MB_OK|MB_ICONEXCLAMATION);
    }
    if (handle) CloseHandle(handle);
    processBusy=0;
    takeSample();
}
/* NT 3.1 has neither WM_CONTEXTMENU nor LB_ITEMFROMPOINT; rows are fixed height. */
static void processContextMenu(LPARAM position)
{
    POINT pt;
    int item;
    pt.x=(short)LOWORD(position); pt.y=(short)HIWORD(position);
    item=(int)SendMessageA(processList,LB_GETTOPINDEX,0,0)+pt.y/rowHeight;
    if (pt.y<0 || item>=(int)processCount) return;
    SendMessageA(processList,LB_SETCURSEL,(WPARAM)item,0);
    updateProcessControls();
    ClientToScreen(processList,&pt);
    TrackPopupMenu(processMenu,TPM_LEFTALIGN|TPM_RIGHTBUTTON,pt.x,pt.y,0,mainWindow,NULL);
}
static void createProcessControls(void)
{
    int i;
    HDC dc;
    TEXTMETRICA tm;
    HFONT old;
    measureTabs();
    tabBar=CreateWindowA(TAB_CLASS,"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,1,1,
        mainWindow,(HMENU)ID_TAB,instance,NULL);
    dc=GetDC(mainWindow); old=(HFONT)SelectObject(dc,uiFont);
    GetTextMetricsA(dc,&tm); rowHeight=tm.tmHeight+4;
    SelectObject(dc,old); ReleaseDC(mainWindow,dc);
    for(i=0;i<COLUMNS;++i) headers[i]=CreateWindowA("BUTTON",columnNames[i],
        WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,0,0,1,1,mainWindow,(HMENU)(WPARAM)(ID_COLUMN+i),instance,NULL);
    processList=CreateWindowA("LISTBOX","",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_BORDER|WS_VSCROLL|
        LBS_OWNERDRAWFIXED|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,0,0,1,1,mainWindow,(HMENU)ID_LIST,instance,NULL);
    endButton=CreateWindowA("BUTTON","&End Process",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,
        0,0,1,1,mainWindow,(HMENU)ID_ENDPROCESS,instance,NULL);
    SendMessageA(processList,WM_SETFONT,(WPARAM)uiFont,FALSE);
    SendMessageA(endButton,WM_SETFONT,(WPARAM)uiFont,FALSE);
    for(i=0;i<COLUMNS;++i) SendMessageA(headers[i],WM_SETFONT,(WPARAM)uiFont,FALSE);
    layoutProcessControls(); updateProcessControls();
}
