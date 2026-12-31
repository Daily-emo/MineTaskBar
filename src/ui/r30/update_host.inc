// The About button is the sole entry point. Closing the settings window does
// not destroy the in-flight operation. Only a verified handoff can request exit.
#ifndef MINE_HISTORY_PREVIEW
    void CheckUpdate(){
        if(sessionEnding_||testRequested_)return;
        updater_.check(GetTickCount64());
        RefreshUpdateUI();
    }
    void ProgressUpdate(){
        if(sessionEnding_||testRequested_||!updater_.poll(GetTickCount64()))return;
        RefreshUpdateUI();
        if(updater_.committed())PostQuitMessage(0);
    }
    int CommitUpdateExit(){
        if(!StopMonitoring()){
            MessageBoxW(sessionWindow_,L"配置、历史记录或测温会话未能正常关闭。更新已取消，原程序文件保留。",L"MineTaskBar 更新",MB_ICONWARNING);
            return 8;
        }
        return tb::update::committedExit;
    }
#else
    void ProgressUpdate(){}
#endif
