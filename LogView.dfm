object Form1: TForm1
  Left = 375
  Top = 314
  Width = 870
  Height = 640
  Caption = 'Form1'
  Color = clBtnFace
  Font.Charset = DEFAULT_CHARSET
  Font.Color = clWindowText
  Font.Height = -11
  Font.Name = 'MS Sans Serif'
  Font.Style = []
  Menu = MainMenu
  OldCreateOrder = False
  PixelsPerInch = 96
  TextHeight = 13
  object Splitter1: TSplitter
    Left = 185
    Top = 41
    Width = 3
    Height = 534
    Cursor = crHSplit
  end
  object Panel1: TPanel
    Left = 0
    Top = 0
    Width = 862
    Height = 41
    Align = alTop
    Caption = 'Panel1'
    TabOrder = 0
  end
  object Panel2: TPanel
    Left = 0
    Top = 41
    Width = 185
    Height = 534
    Align = alLeft
    Caption = 'Panel2'
    TabOrder = 1
  end
  object StatusBar1: TStatusBar
    Left = 0
    Top = 575
    Width = 862
    Height = 19
    Panels = <>
    SimplePanel = False
  end
  object Editor: TRichEdit
    Left = 188
    Top = 41
    Width = 674
    Height = 534
    Align = alClient
    Lines.Strings = (
      'Editor')
    TabOrder = 3
  end
  object MainMenu: TMainMenu
    Left = 264
    Top = 136
    object File1: TMenuItem
      Caption = 'File'
      object Open: TMenuItem
        Caption = 'Open'
        OnClick = OpenClick
      end
      object Save: TMenuItem
        Caption = 'Save'
      end
      object N1: TMenuItem
        Caption = '-'
      end
      object Exit: TMenuItem
        Caption = 'Exit'
      end
    end
  end
  object OpenDialog: TOpenDialog
    DefaultExt = 'log'
    FileName = '*.log'
    Filter = 'Logfiles|*.log'
    Title = 'Open Logfile'
    Left = 264
    Top = 176
  end
end
