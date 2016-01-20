//---------------------------------------------------------------------------

#include <vcl.h>
#pragma hdrstop
#include <Vcl.Styles.hpp>
#include <Vcl.Themes.hpp>
#include "System.Win.Registry.hpp"
USEFORM("UserLogStyles.cpp", UsrLogForm);
USEFORM("Syntax.cpp", frmSyntax);
USEFORM("SearchStatusForm.cpp", SearchStatus);
USEFORM("Main.cpp", MainForm);
//---------------------------------------------------------------------------
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
	try
	{
		Application->Initialize();

		TRegistry* reg = new TRegistry( KEY_READ );
		reg->RootKey = HKEY_CURRENT_USER;
		bool openResult = reg->OpenKey( "Software\\Tecan\\LogView\\", true );
		if( openResult )
		{
			AnsiString style = reg->ReadString( "Style" );
			if( style == "" )
				style = "Windows10";

			Application->Title = "Tecan Integration Group Log Viewer";
		TStyleManager::TrySetStyle( style );
		}

		reg->CloseKey();
		reg->Free();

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

	return 0;
}
//---------------------------------------------------------------------------
