object MainForm: TMainForm
  Left = 186
  Top = 156
  Caption = 'Pegasus Logfile Viewer'
  ClientHeight = 715
  ClientWidth = 1183
  Color = clBtnFace
  Font.Charset = DEFAULT_CHARSET
  Font.Color = clWindowText
  Font.Height = -11
  Font.Name = 'MS Sans Serif'
  Font.Style = []
  Menu = MainMenu
  OldCreateOrder = False
  Scaled = False
  OnCreate = FormCreate
  OnDestroy = FormDestroy
  PixelsPerInch = 96
  TextHeight = 13
  object Splitter1: TSplitter
    Left = 120
    Top = 41
    Height = 650
    Color = clHighlight
    ParentColor = False
    ExplicitHeight = 658
  end
  object Splitter3: TSplitter
    Left = 880
    Top = 41
    Height = 650
    Align = alRight
    Color = clHighlight
    ParentColor = False
    ExplicitLeft = 888
    ExplicitHeight = 658
  end
  object Panel1: TPanel
    Left = 0
    Top = 0
    Width = 1183
    Height = 41
    Align = alTop
    TabOrder = 0
    object btnAll: TButton
      Left = 8
      Top = 8
      Width = 33
      Height = 25
      Hint = 'Select all threads'
      Caption = 'all'
      TabOrder = 0
      OnClick = SelectAll1Click
    end
    object btnNone: TButton
      Left = 40
      Top = 8
      Width = 33
      Height = 25
      Hint = 'Remove all thread selections'
      Caption = 'none'
      TabOrder = 1
      OnClick = SelectNone1Click
    end
    object btnReverse: TButton
      Left = 72
      Top = 8
      Width = 49
      Height = 25
      Hint = 'Reverse the thread selection'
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
      Hint = 'Find the string in the current file'
      Caption = 'find'
      TabOrder = 4
      OnClick = btnSearchClick
    end
    object btnSearchNext: TButton
      Left = 637
      Top = 8
      Width = 65
      Height = 25
      Hint = 'Find next match in file'
      Caption = 'find next'
      TabOrder = 5
      OnClick = btnSearchNextClick
    end
    object btnUserLogStyles: TButton
      Left = 136
      Top = 8
      Width = 75
      Height = 25
      Hint = 'Define or update the log formatting styles'
      Caption = 'Style Def'
      TabOrder = 6
      OnClick = btnUserLogStylesClick
    end
    object btnSerachBar: TButton
      Left = 710
      Top = 8
      Width = 65
      Height = 25
      Hint = 'Show or hide the search side bar'
      Caption = 'search'
      TabOrder = 7
      OnClick = btnSerachBarClick
    end
    object btnSyntax: TButton
      Left = 782
      Top = 8
      Width = 83
      Height = 25
      Hint = 'Display a window with the search syntax'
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
      ParentShowHint = False
      ShowHint = True
      TabOrder = 9
      OnClick = btnExceptionsClick
    end
    object btnWarnings: TBitBtn
      Left = 912
      Top = 8
      Width = 33
      Height = 25
      Hint = 'Search for warnings'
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
      TabOrder = 10
      OnClick = btnWarningsClick
    end
    object btnError: TBitBtn
      Left = 952
      Top = 8
      Width = 33
      Height = 25
      Hint = 'Search for Errors'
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
      ParentShowHint = False
      ShowHint = True
      TabOrder = 11
      OnClick = btnErrorClick
    end
    object chkFollow: TCheckBox
      Left = 996
      Top = 12
      Width = 49
      Height = 17
      Hint = 
        'Automatically update the log view if new data is written to the ' +
        'log file'
      Caption = 'follow'
      ParentShowHint = False
      ShowHint = True
      TabOrder = 12
      OnClick = chkFollowClick
    end
    object btnEnd: TBitBtn
      Left = 1051
      Top = 8
      Width = 33
      Height = 25
      Hint = 'Goto end of file and follow tail'
      Glyph.Data = {
        36030000424D3603000000000000360000002800000010000000100000000100
        1800000000000003000000000000000000000000000000000000FFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        4234FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFF533AFF4A36FF4234FFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF663FFF5C3CFF
        533AFF4A36FF4234FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF5C3CFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        663FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF7041FFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        7A43FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF8346FFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFE
        8B49FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF0000FF0000F300
        00E40000D70000CAFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFF1616FE0909FE0000FA0000EB0000DEFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF2A2AFF1D1DFF10
        10FE0000FF0000F3FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFF3939FF2F2FFF2222FF1616FE0909FEFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF
        FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF}
      ParentShowHint = False
      ShowHint = True
      TabOrder = 13
      OnClick = btnEndClick
    end
  end
  object Panel2: TPanel
    Left = 0
    Top = 41
    Width = 120
    Height = 650
    Align = alLeft
    TabOrder = 1
    object Splitter2: TSplitter
      Left = 1
      Top = 293
      Width = 118
      Height = 6
      Cursor = crVSplit
      Align = alBottom
      ExplicitTop = 301
    end
    object Panel5: TPanel
      Left = 1
      Top = 299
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
          Hint = 
            'If selected the styles marked below are hidden from the log. Oth' +
            'erwise only these styles are shown.'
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
      Height = 292
      Align = alClient
      Caption = 'Panel6'
      TabOrder = 1
      object ThreadBox: TCheckListBox
        Left = 1
        Top = 25
        Width = 116
        Height = 266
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
  object statusPanel: TPanel
    Left = 0
    Top = 691
    Width = 1183
    Height = 24
    Align = alBottom
    TabOrder = 2
    object ledActive: TmLED
      Left = 1159
      Top = 1
      Width = 23
      Height = 22
      Align = alRight
      AutoSize = True
      Picture.Data = {
        07544269746D61707A080000424D7A0800000000000036000000280000001700
        0000170000000100200000000000440800000000000000000000000000000000
        0000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C00000000000000000000000
        00000000000000000000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C00000000000000000000000000000000000000000000000
        0000000000000000000000008000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000000000000000800000000000008000000080000000800000008000000080
        0000000000000000800000000000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000000000000000
        8000000000000080000000800000008000000080000000800000008000000080
        0000000000000000800000000000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C00000000000000000000080
        0000008000000080000000800000008000000080000080808000008000000080
        00000000000000000000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000000000000000000000800000008000000080
        0000008000000080000000800000008000000080000080808000008000000080
        00000000000000000000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C00000000000000000000080000000800000008000000080
        0000008000000080000000800000008000000080000080808000008000000000
        000000000000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000000000000000000000800000C0C0C00000800000008000000080
        0000008000000080000000800000008000000080000000800000000000000000
        0000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000000080000000000000800000C0C0C0000080000000800000008000000080
        000000800000008000000080000000800000008000000000000000000000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C0000000
        8000000000000080000000800000FFFFFF000080000000800000008000000080
        0000008000000080000000800000008000000000000000000000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C0000000
        00000000000000800000FFFFFF00FFFFFF000080000000800000008000000080
        000000800000008000000000000000000000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000000080000000
        8000000000000080000000800000C0C0C000C0C0C00000800000008000000080
        0000000000000000800000000000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000000080000000
        8000000000000080000000800000008000000080000000800000000000000000
        800000000000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000000080000000
        000000000000000000000000000000000000000000000000000000000000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C0000000
        800000008000000000000000000000000000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0C000C0C0
        C000C0C0C000}
      Transparent = True
      Size = lzNormal
      State = lsOFF
      Color = lcGreen
      About = 
        'Version 1.0, 2001'#174' Mats Asplund, EMail: masprod@telia.com, Site:' +
        ' http://go.to/masdp'
      ExplicitHeight = 23
    end
    object Progress: TProgressBar
      Left = 1
      Top = 1
      Width = 200
      Height = 22
      Align = alLeft
      Smooth = True
      Step = 1
      TabOrder = 0
    end
  end
  object Panel4: TPanel
    Left = 123
    Top = 41
    Width = 757
    Height = 650
    Align = alClient
    TabOrder = 3
    object PaintBox: TPaintBox
      Left = 1
      Top = 1
      Width = 738
      Height = 632
      Align = alClient
      Color = clWhite
      Font.Charset = ANSI_CHARSET
      Font.Color = clWindowText
      Font.Height = -13
      Font.Name = 'Arial'
      Font.Style = []
      ParentColor = False
      ParentFont = False
      OnClick = PaintBoxClick
      OnPaint = PaintBoxPaint
      ExplicitLeft = 9
      ExplicitTop = 9
      ExplicitHeight = 636
    end
    object ScrollH: TScrollBar
      Left = 1
      Top = 633
      Width = 755
      Height = 16
      Align = alBottom
      PageSize = 0
      TabOrder = 0
      OnChange = ScrollHChange
    end
    object ScrollV: TScrollBar
      Left = 739
      Top = 1
      Width = 17
      Height = 632
      Align = alRight
      Kind = sbVertical
      LargeChange = 20
      PageSize = 20
      TabOrder = 1
      OnChange = ScrollVChange
    end
  end
  object pnlSearch: TPanel
    Left = 883
    Top = 41
    Width = 300
    Height = 650
    Align = alRight
    TabOrder = 4
    object Splitter4: TSplitter
      Left = 1
      Top = 323
      Width = 298
      Height = 3
      Cursor = crVSplit
      Align = alBottom
      Color = clHighlight
      ParentColor = False
      ExplicitTop = 331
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
        Width = 49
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
      Top = 326
      Width = 298
      Height = 323
      Style = lbOwnerDrawFixed
      Align = alBottom
      ItemHeight = 13
      TabOrder = 1
      OnClick = FindListClick
      OnDrawItem = FindListDrawItem
      OnKeyPress = FindListKeyPress
    end
    object FileList: TListBox
      Left = 1
      Top = 73
      Width = 298
      Height = 250
      Align = alClient
      ItemHeight = 13
      TabOrder = 2
      OnClick = FileListClick
    end
  end
  object MainMenu: TMainMenu
    Left = 240
    Top = 112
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
    object Style1: TMenuItem
      Caption = 'Style'
      object Windows1: TMenuItem
        Caption = 'Windows'
        OnClick = Windows1Click
      end
      object Windows101: TMenuItem
        Caption = 'Windows 10'
        OnClick = Windows101Click
      end
      object Carbon1: TMenuItem
        Caption = 'Carbon'
        OnClick = Carbon1Click
      end
      object Copper1: TMenuItem
        Caption = 'Copper'
        OnClick = Copper1Click
      end
      object Amakrits1: TMenuItem
        Caption = 'Charcoal'
        OnClick = Amakrits1Click
      end
    end
    object CharMode1: TMenuItem
      Caption = 'Char Mode'
      object Name1: TMenuItem
        AutoCheck = True
        Caption = 'Name'
        Checked = True
        RadioItem = True
        OnClick = Name1Click
      end
      object Number1: TMenuItem
        AutoCheck = True
        Caption = 'Number'
        RadioItem = True
        OnClick = Number1Click
      end
    end
  end
  object SaveDialog: TSaveDialog
    DefaultExt = 'rtf'
    FileName = '*.rtf'
    Filter = 'Rich Text Files|*.rtf'
    Title = 'Save formatted logfile'
    Left = 240
    Top = 208
  end
  object StartUp: TTimer
    OnTimer = StartUpTimer
    Left = 244
    Top = 161
  end
  object OpenDialog: TFileOpenDialog
    DefaultExtension = '*.log'
    FavoriteLinks = <>
    FileTypes = <
      item
        DisplayName = 'Logfile'
        FileMask = '*.log'
      end>
    Options = []
    Title = 'Open Logfile'
    Left = 240
    Top = 256
  end
  object SearchFolderDialog: TFileOpenDialog
    FavoriteLinks = <>
    FileTypes = <>
    OkButtonLabel = 'Use Folder'
    Options = [fdoPickFolders]
    Title = 'Logfile Folder'
    Left = 240
    Top = 304
  end
  object DropWatch1: TDropWatch
    WatchControl = Panel4
    Enabled = True
    OnFilesDropped = DropWatch1FilesDropped
    Left = 240
    Top = 352
  end
  object followTimer: TTimer
    OnTimer = followTimerTimer
    Left = 240
    Top = 400
  end
end
