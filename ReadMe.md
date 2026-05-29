## Pegasus Logfile Viewer
The LogView program is used to show logfiles with markup tags in a colorful way.
It also provides extended search capabilities.

### Tags
*	<name> is a named color tag, the format associated to the name will be used
*	<#000> is a single character whose ascii number is given
*	<color=_name_> changes the color of the text
*	<stlye=_style_> changes the style (italic or bold)
*	<background=_colorname_> changes the color of the background

### Default Styles
The following styles are pre defined (but can be changed)
*	DEBUG<color=maroon;style=italic;/background>
*	DEBUGB<color=maroon;style=italic,bold;/background>
*	ROK<background=green>
*	LOK<background=lime>
*	RNOK<background=purple>
*	LNOK<background=fuchsia>
*	RSP<color=gray>
*	RSPOK<color=green>
*	RSPNOK<color=red>
*	PIPE<color=gray;style=bold>
*	PIPEOK<color=green;style=bold>
*	PIPENOK<color=red;style=bold>
*	HIDDEN<color=olive>
*	EVENT<color=navy>
*	STATUS<color=olive>
*	TRACE<color=teal>
*	MESSAGE<color=yellow;background=black>
*	VIALINFO<color=green;style=italic>
*	SQL<color=green>
*	STATUSOK<color=green;style=italic>
*	PIPENOK<color=gray;style=italic>
*	SYNC<color=teal>
*	PIPEANS<color=gray;style=bold>
*	STATUSNOK<color=red;style=italic>
*	RUNNING<background=green;color=white;style=bold>
*	INITIALIZING<background=aqua;color=black;style=bold>
*	WARNING<background=yellow;color=black;style=bold>
*	ERROR<background=red;color=white;style=bold>
*	IDLE<background=white;color=black;style=bold>
*	DEVICESTATUS<background=blue;color=white;style=bold>

### Search Syntax
The search string can contain special wildchars as outlined below:

*	a star * can be zero to any number of any character
*	a questionmark ? is exactly one character but can be any character
*	[a-z]	is exactly one character in the range a .. z
*	[gGn]	is exactly one character, either g or G or n
*	[^a-z]	is exactly one character which is not in the range a .. z
*	[a-z|n]	is exactly n characters in this case in the range a .. z
*	[a-z|-n]	is zero to n characters in this case in the range a .. z
*	[a-z|n-]	is minimum n characters with no upper limit in the range a .. z
*	[a-z|n-m]	is minimum n characters and maximum m characters in the range a .. z
*	[a-z|0-m|subpat]       if a-z appears at least 1 time, subpat must is matched as well otherwise subpat is ignored
*	\char	is exaclty char e.g. \* specifies the character *

E.g. if you search for __"o?[Ww]*[^D]"__ in a file containing "Hello World" a positive match will be shown. 
or even more complex: __"$[0-9|1-4|[.|0-1|[0-9|2]]]"__ would match "$12" or "$12.45" but not "$12.4"

You can of course also search for simple strings.
