//---------------------------------------------------------------------------

#include <vcl.h>
#pragma hdrstop
#include <Vcl.Styles.hpp>
#include <Vcl.Themes.hpp>
USERES("LogView.res");
USEFORM("Main.cpp", MainForm);
USEUNIT("LogEntryUnit.cpp");
USEUNIT("D:\Projects\MyLib\DStore.cpp");
USEUNIT("D:\Projects\MyLib\Utilities.cpp");
USEUNIT("D:\Projects\MyLib\ZLib.pas");
USEUNIT("D:\Projects\MyLib\CheckSum.cpp");
USEFORM("UserLogStyles.cpp", UsrLogForm);
USEFORM("Syntax.cpp", frmSyntax);
USEFORM("SearchStatusForm.cpp", SearchStatus);
//---------------------------------------------------------------------------
WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
        // SawfishAppHook::InstallHook();

        try
        {
                 Application->Initialize();
                 TStyleManager::TrySetStyle("Windows10");
		Application->CreateForm(__classid(TMainForm), &MainForm);
		Application->CreateForm(__classid(TUsrLogForm), &UsrLogForm);
		Application->CreateForm(__classid(TfrmSyntax), &frmSyntax);
		Application->CreateForm(__classid(TSearchStatus), &SearchStatus);
		Application->Run();
        }
        catch (Exception &exception)
        {
                 Application->ShowException(&exception);
        }

        // SawfishAppHook::RemoveHook();
        return 0;
}
//---------------------------------------------------------------------------
