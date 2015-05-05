object MainForm: TMainForm
  Left = 186
  Top = 156
  Width = 1199
  Height = 773
  Caption = 'Pegasus Logfile Viewer'
  Color = clBtnFace
  Font.Charset = DEFAULT_CHARSET
  Font.Color = clWindowText
  Font.Height = -11
  Font.Name = 'MS Sans Serif'
  Font.Style = []
  Menu = MainMenu
  OldCreateOrder = False
  Position = poDefaultPosOnly
  Scaled = False
  OnCreate = FormCreate
  OnDestroy = FormDestroy
  PixelsPerInch = 96
  TextHeight = 13
  object Splitter1: TSplitter
    Left = 120
    Top = 41
    Width = 3
    Height = 658
    Cursor = crHSplit
    Color = clHighlight
    ParentColor = False
  end
  object Splitter3: TSplitter
    Left = 888
    Top = 41
    Width = 3
    Height = 658
    Cursor = crHSplit
    Align = alRight
    Color = clHighlight
    ParentColor = False
  end
  object Panel1: TPanel
    Left = 0
    Top = 0
    Width = 1191
    Height = 41
    Align = alTop
    TabOrder = 0
    object btnAll: TButton
      Left = 8
      Top = 8
      Width = 33
      Height = 25
      Caption = 'all'
      TabOrder = 0
      OnClick = SelectAll1Click
    end
    object btnNone: TButton
      Left = 40
      Top = 8
      Width = 33
      Height = 25
      Caption = 'none'
      TabOrder = 1
      OnClick = SelectNone1Click
    end
    object btnReverse: TButton
      Left = 72
      Top = 8
      Width = 49
      Height = 25
      Caption = 'reverse'
      TabOrder = 2
      OnClick = RevertSelection1Click
    end
    object txtSearch: TEdit
      Left = 224
      Top = 8
      Width = 329
      Height = 21
      TabOrder = 3
      OnKeyPress = txtSearchKeyPress
    end
    object btnSearch: TButton
      Left = 566
      Top = 8
      Width = 65
      Height = 25
      Caption = 'find'
      TabOrder = 4
      OnClick = btnSearchClick
    end
    object btnSearchNext: TButton
      Left = 638
      Top = 8
      Width = 65
      Height = 25
      Caption = 'find next'
      TabOrder = 5
      OnClick = btnSearchNextClick
    end
    object btnUserLogStyles: TButton
      Left = 136
      Top = 8
      Width = 75
      Height = 25
      Caption = 'Style Def'
      TabOrder = 6
      OnClick = btnUserLogStylesClick
    end
    object btnSerachBar: TButton
      Left = 710
      Top = 8
      Width = 65
      Height = 25
      Caption = 'search'
      TabOrder = 7
      OnClick = btnSerachBarClick
    end
    object btnSyntax: TButton
      Left = 782
      Top = 8
      Width = 83
      Height = 25
      Caption = 'search syntax'
      TabOrder = 8
      OnClick = btnSyntaxClick
    end
    object btnExceptions: TBitBtn
      Left = 872
      Top = 8
      Width = 33
      Height = 25
      Hint = 'Search for exceptions'
      ParentShowHint = False
      ShowHint = True
      TabOrder = 9
      OnClick = btnExceptionsClick
      Glyph.Data = {
        36030000424D3603000000000000360000002800000010000000100000000100
        18000000000000030000120B0000120B00000000000000000000FFFFFFCCCCCC
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFCCCCCCFFFFFFFFFFFFFFFFFF726E6BF5F5F5FFFFFFFFFFFFEDEDEDD6D6D6CC
        CCCCD6D6D6EDEDEDFFFFFFFFFFFFF5F5F5726E6BFFFFFFFFFFFFFFFFFF615E5C
        B9B7B5FDFDFDCECECE849DB4265D95004488265D95849DB5CECECEFDFDFDB9B7
        B5615E5CFFFFFFFFFFFFFFFFFF54504E5C5048C2C5C9084C9000438C077CCE00
        46A0077CCF00438B08488BC2C5C95C504854504EFFFFFFFFFFFFFFFFFFBFBDBC
        394C6100428D0F83D60A54AD369AE20045A3369BE30A4FA60D7FD000428B394D
        61BFBDBCFFFFFFFFFFFFFFFFFFFFFFFF0D4C931060B9349BE20E59B34CACEC00
        47A84CACED0E56AD349BE31054A50D4D94FFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        0040892878D15EB4EE216ABF74C5F9004AAF74C5F92166BA5CB3EF286AB90041
        8AFFFFFFFFFFFFFFFFFFCCCCCCDFDFDF003D874B91DE8CCEFB4485CEA4E2FF00
        4EB8A4E2FF4483CB8ACFFD4B86CA003E88DFDFDFCCCCCCFFFFFF716E6A97918B
        003C876FABEAA0DAFF2C7ACE1D70CA0054C11D75D22C7ACDA8E2FF6EA1DB003C
        8997918C716E6AFFFFFFC3C2C06C6258003D880065DC1070D4529AE26EB0EB6E
        B4EF6EB2EF5199E11871CF0055C4003E896C6259C3C2C0FFFFFFFFFFFFEEEEEE
        003E8A5CB1F86DBDF654B1F24AACF14AACF14AACF154B1F267BAF662B1F20043
        8EEEEEEEFFFFFFFFFFFFFFFFFFA19F9D0940791879C62894E22891DE2890DD28
        90DC2890DD2891DE2895E21779C6084079A19F9DFFFFFFFFFFFFFFFFFF575450
        59524E285E9C00549D0570C10479CE0479CE0479CF0571C200549D285E9C5952
        4E575450FFFFFFFFFFFFFFFFFF666260FFFFFFFFFFFF84A4C8165091003E8900
        3D83003E7F16539584A5C8FFFFFFFFFFFF666260FFFFFFFFFFFFFFFFFF74716D
        FFFFFFFFFFFFFFFFFF5B4D41ACA29892887F675D55362A21FFFFFFFFFFFFFFFF
        FF74716DFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF8986824643423E
        3B3A37353483807FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF}
    end
    object btnWarnings: TBitBtn
      Left = 912
      Top = 8
      Width = 33
      Height = 25
      Hint = 'Search for warnings'
      TabOrder = 10
      OnClick = btnWarningsClick
      Glyph.Data = {
        42010000424D4201000000000000420000002800000010000000100000000100
        08000000000000010000120B0000120B000003000000030000000000000000FF
        FF00FFFFFF000200000000000000000000000000000200010101010101010101
        0101010101000001010101010100000101010101010002000101010101000001
        0101010100020200010101010101010101010101000202020001010101000001
        0101010002020202000101010100000101010100020202020200010101000001
        0101000202020202020001010100000101010002020202020202000101000001
        0100020202020202020200010100000101000202020202020202020001000001
        0002020202020202020202000101010100020202020202020202020200010100
        0202020202020202020202020001010002020202020202020202020202000002
        020202020202}
    end
    object btnError: TBitBtn
      Left = 952
      Top = 8
      Width = 33
      Height = 25
      Hint = 'Search for Errors'
      ParentShowHint = False
      ShowHint = True
      TabOrder = 11
      OnClick = btnErrorClick
      Glyph.Data = {
        46010000424D4601000000000000460000002800000010000000100000000100
        08000000000000010000120B0000120B000004000000040000000000FF00FFFF
        FF0000000000FFFFFF0001000000000000000000000000000001000001010101
        0101010101010101000000000101010101020201010101010000010001010101
        0102020101010101000101000001010101010101010101000001030100010101
        0102020101010100010303010000010101020201010100000103030301000101
        0102020101010001030303030100000101020201010000010303030303010001
        0102020101000103030303030301000001020201000001030303030303030100
        0102020100010303030303030303010000010100000103030303030303030301
        0001010001030303030303030303030100000000010303030303030303030303
        01000001030303030303}
    end
  end
  object Panel2: TPanel
    Left = 0
    Top = 41
    Width = 120
    Height = 658
    Align = alLeft
    Caption = 'Panel2'
    TabOrder = 1
    object Splitter2: TSplitter
      Left = 1
      Top = 301
      Width = 118
      Height = 6
      Cursor = crVSplit
      Align = alBottom
    end
    object Panel5: TPanel
      Left = 1
      Top = 307
      Width = 118
      Height = 350
      Align = alBottom
      Caption = 'Panel5'
      TabOrder = 0
      object Panel8: TPanel
        Left = 1
        Top = 1
        Width = 116
        Height = 24
        Align = alTop
        TabOrder = 0
        object chkIgnore: TCheckBox
          Left = 8
          Top = 4
          Width = 97
          Height = 17
          Caption = 'Ignore Style'
          Checked = True
          State = cbChecked
          TabOrder = 0
          OnClick = chkIgnoreClick
        end
      end
      object StyleBox: TCheckListBox
        Left = 1
        Top = 25
        Width = 116
        Height = 324
        OnClickCheck = StyleBoxClickCheck
        Align = alClient
        ItemHeight = 13
        TabOrder = 1
      end
    end
    object Panel6: TPanel
      Left = 1
      Top = 1
      Width = 118
      Height = 300
      Align = alClient
      Caption = 'Panel6'
      TabOrder = 1
      object ThreadBox: TCheckListBox
        Left = 1
        Top = 25
        Width = 116
        Height = 274
        OnClickCheck = ThreadBoxClickCheck
        Align = alClient
        ItemHeight = 13
        TabOrder = 0
      end
      object Panel7: TPanel
        Left = 1
        Top = 1
        Width = 116
        Height = 24
        Align = alTop
        Caption = 'Thread List'
        TabOrder = 1
      end
    end
  end
  object Panel3: TPanel
    Left = 0
    Top = 699
    Width = 1191
    Height = 20
    Align = alBottom
    Caption = 'Panel3'
    TabOrder = 2
    object Progress: TProgressCyl
      Left = 1
      Top = 1
      Width = 1189
      Height = 18
      Align = alClient
      BackBorderColor = clBlack
      BackColor = clBtnFace
      BackStyle.IntensityRGB = 255
      BackStyle.Intensity = 4
      BackStyle.IntensityFactor = -1
      BackStyle.RangeRGB = 255
      BackStyle.ColorRGB = 255
      BackStyle.ColorFactor = -1
      BackStyle.LightAngle = -3
      BevelColor = clBtnFace
      BevelInner = bvRaised
      BevelOuter = bvLowered
      BevelWidth = 1
      BorderWidth = 0
      Color = clBtnFace
      CylinderEffect = ceMaximum
      Font.Charset = DEFAULT_CHARSET
      Font.Color = clBlack
      Font.Height = -12
      Font.Name = 'Arial'
      Font.Style = [fsBold]
      FontEffect = feShadowBottomRight
      FontOrientation = foLeftToRight
      FontShadowColor = clBtnFace
      ForeColor = clBlue
      ForeLineColor = clHighlight
      ForeStyle.IntensityRGB = 255
      ForeStyle.Intensity = 4
      ForeStyle.IntensityFactor = -1
      ForeStyle.RangeRGB = 255
      ForeStyle.ColorRGB = 255
      ForeStyle.ColorFactor = -1
      ForeStyle.LightAngle = -3
      Max = 100
      Orientation = pbHorizontal
      ParentFont = False
      Position = 0
      ProEffect = peCustom
      ShowText = True
      Text = '%'
      TextDone = 'finished'
      Step = 1
      StopAtMax = True
    end
  end
  object Panel4: TPanel
    Left = 123
    Top = 41
    Width = 765
    Height = 658
    Align = alClient
    TabOrder = 3
    object PaintBox: TPaintBox
      Left = 1
      Top = 1
      Width = 746
      Height = 640
      Align = alClient
      Color = clWhite
      Font.Charset = ANSI_CHARSET
      Font.Color = clWindowText
      Font.Height = -13
      Font.Name = 'Arial'
      Font.Style = []
      ParentColor = False
      ParentFont = False
      OnPaint = PaintBoxPaint
    end
    object ScrollH: TScrollBar
      Left = 1
      Top = 641
      Width = 763
      Height = 16
      Align = alBottom
      PageSize = 0
      TabOrder = 0
      OnChange = ScrollHChange
    end
    object ScrollV: TScrollBar
      Left = 747
      Top = 1
      Width = 17
      Height = 640
      Align = alRight
      Kind = sbVertical
      LargeChange = 20
      PageSize = 20
      TabOrder = 1
      OnChange = ScrollVChange
    end
  end
  object pnlSearch: TPanel
    Left = 891
    Top = 41
    Width = 300
    Height = 658
    Align = alRight
    TabOrder = 4
    object Splitter4: TSplitter
      Left = 1
      Top = 331
      Width = 298
      Height = 3
      Cursor = crVSplit
      Align = alBottom
      Color = clHighlight
      ParentColor = False
    end
    object Panel9: TPanel
      Left = 1
      Top = 1
      Width = 298
      Height = 72
      Align = alTop
      TabOrder = 0
      object btnFindAll: TButton
        Left = 7
        Top = 7
        Width = 65
        Height = 25
        Hint = 'find all occurencies in the current file'
        Caption = 'find all'
        ParentShowHint = False
        ShowHint = True
        TabOrder = 0
        OnClick = btnFindAllClick
      end
      object btnFindInFiles: TButton
        Left = 71
        Top = 7
        Width = 65
        Height = 25
        Hint = 'find all files which contain the search string'
        Caption = 'find in files'
        ParentShowHint = False
        ShowHint = True
        TabOrder = 1
        OnClick = btnFindInFilesClick
      end
      object txtSearchPath: TEdit
        Left = 8
        Top = 40
        Width = 153
        Height = 21
        TabOrder = 2
        Text = 'C:'
      end
      object btnSelect: TButton
        Left = 168
        Top = 39
        Width = 22
        Height = 25
        Hint = 'Select the path to look in'
        Caption = '?'
        ParentShowHint = False
        ShowHint = True
        TabOrder = 3
        OnClick = btnSelectClick
      end
      object chkSub: TCheckBox
        Left = 144
        Top = 12
        Width = 97
        Height = 17
        Hint = 'search also in sub folders'
        Caption = 'sub'
        ParentShowHint = False
        ShowHint = True
        TabOrder = 4
      end
    end
    object FindList: TListBox
      Left = 1
      Top = 334
      Width = 298
      Height = 323
      Align = alBottom
      ItemHeight = 13
      Style = lbOwnerDrawFixed
      TabOrder = 1
      OnClick = FindListClick
      OnDrawItem = FindListDrawItem
      OnKeyPress = FindListKeyPress
    end
    object FileList: TListBox
      Left = 1
      Top = 73
      Width = 298
      Height = 258
      Align = alClient
      ItemHeight = 13
      TabOrder = 2
      OnClick = FileListClick
    end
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
        Caption = 'Save as RTF'
        OnClick = SaveClick
      end
      object N1: TMenuItem
        Caption = '-'
      end
      object Exit: TMenuItem
        Caption = 'Exit'
        OnClick = ExitClick
      end
    end
    object Thread1: TMenuItem
      Caption = 'Thread'
      object SelectAll1: TMenuItem
        Caption = 'Select All'
        OnClick = SelectAll1Click
      end
      object SelectNone1: TMenuItem
        Caption = 'Select None'
        OnClick = SelectNone1Click
      end
      object RevertSelection1: TMenuItem
        Caption = 'Revert Selection'
        OnClick = RevertSelection1Click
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
  object SaveDialog: TSaveDialog
    DefaultExt = 'rtf'
    FileName = '*.rtf'
    Filter = 'Rich Text Files|*.rtf'
    Title = 'Save formatted logfile'
    Left = 304
    Top = 176
  end
  object StartUp: TTimer
    OnTimer = StartUpTimer
    Left = 356
    Top = 129
  end
  object SearchFolderDialog: TPBFolderDialog
    Flags = [ShowPath]
    NewFolderVisible = True
    NewFolderEnabled = False
    LabelCaptions.Strings = (
      'Default=Current folder:'
      '0009=Current folder:'
      '0406=Valgt mappe:'
      '0407=Ausgewählter Ordner:'
      '0409=Current folder:'
      '0410=Cartella selezionata:'
      '0413=Huidige map'
      '0416=Pasta Atual:'
      '0807=Ausgewählter Ordner:'
      '0809=Current folder:'
      '0810=Cartella selezionata:'
      '0C07=Ausgewählter Ordner:'
      '0C09=Current folder:'
      '1007=Ausgewählter Ordner:'
      '1009=Current folder:'
      '1407=Ausgewählter Ordner:'
      '1409=Current folder:'
      '1809=Current folder:'
      '1C09=Current folder:'
      '2009=Current folder:'
      '2809=Current folder:'
      '2C09=Current folder:')
    NewFolderCaptions.Strings = (
      'Default=New folder'
      '0009=New folder'
      '0406=Ny mappe'
      '0407=Neuer Ordner'
      '0409=New folder'
      '0410=Nuova Cartella'
      '0413=Nieuwe map'
      '0416=Nova Pasta'
      '0807=Neuer Ordner'
      '0809=New folder'
      '0810=Nuova Cartella'
      '0C07=Neuer Ordner'
      '0C09=New folder'
      '1007=Neuer Ordner'
      '1009=New folder'
      '1407=Neuer Ordner'
      '1409=New folder'
      '1809=New folder'
      '1C09=New folder'
      '2009=New folder'
      '2809=New folder'
      '2C09=New folder')
    Left = 363
    Top = 185
  end
  object DropWatch1: TDropWatch
    WatchControl = FileList
    Enabled = True
    OnFilesDropped = DropWatch1FilesDropped
    Left = 531
    Top = 169
  end
  object DropWatch2: TDropWatch
    WatchControl = ThreadBox
    Enabled = True
    OnFilesDropped = DropWatch1FilesDropped
    Left = 499
    Top = 233
  end
end
