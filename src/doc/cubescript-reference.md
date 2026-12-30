# CubeScript Language Reference

This document provides a comprehensive reference for the CubeScript scripting language used in Red Eclipse for configuration, UI, and game logic.

## Syntax Fundamentals

### Basic Syntax Rules
- **Variables**: `$varname` - Access variable value
- **Blocks**: `[code]` - Group statements
- **Arguments**: `$arg1`, `$arg2`, etc. - Function parameters
- **Lists**: Space-separated values
- **Comments**: `//` for single-line comments

### Variable Types and Operations

#### Integer Operations
```cubescript
// Arithmetic operators
x = (+ $a $b)             // Addition
x = (- $a $b)             // Subtraction  
x = (* $a $b)             // Multiplication
x = (div $a $b)           // Division
x = (mod $a $b)           // Modulo

// Comparison operators
if (= $a $b) [ echo "Equal" ]
if (!= $a $b) [ echo "Not equal" ]
if (< $a $b) [ echo "Less than" ]
if (> $a $b) [ echo "Greater than" ]
if (<= $a $b) [ echo "Less or equal" ]
if (>= $a $b) [ echo "Greater or equal" ]

// Bitwise operations
x = (& $a $b)             // Bitwise AND
x = (| $a $b)             // Bitwise OR
x = (^ $a $b)             // Bitwise XOR
x = (~ $a)                // Bitwise NOT
x = (<< $a $shift)        // Left shift
x = (>> $a $shift)        // Right shift
x = (&~ $a $b)            // AND NOT (clear bits)
```

#### Floating Point Operations
```cubescript
// Float arithmetic (note the 'f' suffix)
x = (+f $a $b)            // Float addition
x = (-f $a $b)            // Float subtraction
x = (*f $a $b)            // Float multiplication
x = (divf $a $b)          // Float division
x = (modf $a $b)          // Float modulo

// Float comparisons
if (=f $a $b) [ echo "Float equal" ]
if (!=f $a $b) [ echo "Float not equal" ]
if (<f $a $b) [ echo "Float less than" ]
if (>f $a $b) [ echo "Float greater than" ]
```

#### String Operations
```cubescript
// String comparison
if (=s $str1 $str2) [ echo "Strings equal" ]
if (!=s $str1 $str2) [ echo "Strings not equal" ]
if (~=s $str1 $str2) [ echo "Strings equal, ignoring case" ]

// String manipulation
x = (concatword $str1 $str2 $str3)         // Concatenate strings
x = (substr $string $start $length)        // Extract substring
x = (strlen $string)                       // String length
x = (strstr $haystack $needle)             // Find substring (returns position or -1)
x = (listlen $list)                        // List length
x = (at $list $index)                      // Get list element at index
```

### Control Flow

#### Conditional Statements
```cubescript
// Basic if statement
if (> $health 50) [
    echo "Health is good"
]

// If-else statement
if (> $health 50) [
    echo "Health is good"
] [
    echo "Health is low"
]

// Nested conditions
if (> $health 75) [
    echo "Excellent health"
] [
    if (> $health 25) [
        echo "Fair health"
    ] [
        echo "Critical health"
    ]
]

// Boolean operators
if (&& (> $health 50) (< $health 100)) [
    echo "Health in normal range"
]

if (|| (< $health 25) (> $health 75)) [
    echo "Health needs attention"
]

if (! $gameover) [
    echo "Game continues"
]
```

#### Loops
```cubescript
// Basic loop
loop i 10 [
    echo (concatword "Iteration: " $i)
]

// Loop with variables
count = 5
loop i $count [
    echo (concatword "Count: " $i " of " $count)
]

// Nested loops
loop x 3 [
    loop y 3 [
        echo (concatword "Position: " $x "," $y)
    ]
]
```

### Functions and Aliases

#### Function Definition
```cubescript
// Simple function
greet = [
    echo (concatword "Hello " $arg1)
]
greet "World"

// Function with multiple parameters
addnumbers = [
    total = (+ $arg1 $arg2)
    echo (concatword $arg1 " + " $arg2 " = " $total)
    result $total
]
sum = (addnumbers 5 10)

// Function with validation
safedivide = [
    if (!= $arg2 0) [
        result (divf $arg1 $arg2)
    ] [
        echo "Error: Division by zero"
        result 0
    ]
]

// Complex function example
getrandomweapon = [
    local weapons
    weapons = [pistol rifle shotgun smg flamer plasma]
    result (at $weapons (rnd (listlen $weapons)))
]
weapon = (getrandomweapon)
```

#### Local Variables
```cubescript
// Use 'local' to create function-scoped variables
calculate = [
    local temp total
    temp = (* $arg1 $arg1)
    total = (+ $temp $arg2)
    echo (concatword "Result: " $total)
    result $total
]
```

### Advanced Features

#### List Manipulation
```cubescript
// Create and manipulate lists
weapons = [claw pistol sword shotgun smg]
echo (concatword "Weapon count: " (listlen $weapons))
echo (concatword "First weapon: " (at $weapons 0))
echo (concatword "Last weapon: " (at $weapons -1))

// Add to list
weapons = (concat $weapons [flamer plasma])

// Search in list (listfind returns the index of the first match, or -1)
findweapon = [
    result (listfind w $weapons [=s $w $arg1])
]
pistolindex = (findweapon "pistol")
```

#### String Processing
```cubescript
// String manipulation examples
processname = [
    local name clean
    name = $arg1
    
    // Replace unwanted characters
    clean = (strreplace $name "_" " ")
    clean = (strreplace $clean "-" " ")
    
    // Capitalize first letter
    if (strlen $clean) [
        first = (substr $clean 0 1)
        rest = (substr $clean 1)
        result (concatword (strupper $first) (strlower $rest))
    ] [
        result ""
    ]
]

playername = (processname "john_doe")
```

#### Escaping for HTML and scripts
`htmlescape` turns `& < > " '` into entities, for text going into HTML such as a page template. `jsonescape` returns its argument as a quoted JSON string with `< > &` written as `\u00XX`, so it is also safe inside a `<script>`. Both are pure string functions, safe in map scripts.
```cubescript
format [<a href="%1">%2</a><script>go(%3);</script>] (htmlescape $url) (htmlescape $label) (jsonescape $url)
```

## UI System Integration

### UI Event Handling
```cubescript
// UI event handlers
ui_gameui_variables_on_open = [
    ui_gameui_variables_index = 0
    ui_gameui_variables_num = -1
    ui_gameui_variables_page = 0
    ui_gameui_variables_reset = 1
    echo "Variables UI opened"
]

ui_gameui_variables_on_close = [
    echo "Variables UI closed"
]

// Button actions
ui_button_action = [
    if (=s $arg1 "ok") [
        echo "OK button pressed"
        hideui $uiname
    ] [
        if (=s $arg1 "cancel") [
            echo "Cancel button pressed"
            hideui $uiname
        ]
    ]
]
```

### Keys a UI takes
`uikeypress <keys> <action>`, called while a window is built, has that window take the keys named (as in `config/keymap.cfg`) while it's showing and taking input. The action runs on the key's press instead of its bind, and the release is kept from the bind too. A focused text field still gets its keys first. Give the keys each time the window is built, only while they're wanted: those it stops giving go back to their binds at once. Escape and the mouse buttons can't be taken (use `uiescpress` and the click commands), and map UIs can't take keys.

```cubescript
// the arrows turn a wheel while it's on screen, and Return goes on, whatever they're bound to
uikeypress "LEFT"              [mywheel_turn -1]
uikeypress "RIGHT"             [mywheel_turn 1]
uikeypress "RETURN KP_ENTER"   [mywizard_next]
```

### UI Element Creation
```cubescript
// Switch toggling one bit of a variable (gameui widgets, config/ui/game/widgets/)
ui_gameui_example_flags = [
    ui_gameui_compactswitch playerauras [
        p_tip = "Glow around other players"
        p_get = [& $arg1 4]
        p_set = [? $arg1 (| $playerauras 4) (&~ $playerauras 4)]
        p_id  = #(gameui_get_id compactswitch)
    ]
]

// Dynamic UI generation (W_NAMES lists weapon names in W_ENUM order, W_MAX is the count)
// '#' definitions expand #(...) once when defined: here it reserves W_MAX widget ids.
// p_on_click runs a frame later, so it is built as a string while the loop variable still exists.
# createweaponbuttons = [
    local _base
    _base = #(gameui_get_id button $W_MAX)

    loop i $W_MAX [
        ui_gameui_button [
            p_label    = (at $W_NAMES $i)
            p_on_click = (concat weapon $i)
            p_id       = (+ $_base $i)
        ]
    ]
]
```

### Text Fields
A text field is bound to a variable or alias and sized like any other element: `minw` and `minh` are UI units, and `uistyle clamp*` and the parent stretch it. It never clips or scrolls itself. Its natural size is its whole text, so put it inside `uiscroll` (with scrollbars if wanted) to show part of it, and while it has focus it moves that scroll box to keep the caret in view. Use `uiscroll` rather than `uiclip`, which sets its offset from its arguments every build.

```cubescript
// uitextfield <var> <minw> [on change] <scale> <immediate> [children] <keyfilter> <limit> <flags>
// uitextarea  <var> <minw> <minh> <limit> [on change] <scale> <immediate> [children] <keyfilter> <flags>
// uikeyfield / uicombokeyfield <var> <minw> [on change] <scale> [children]
uiscroll 0.3 0 [
    uitextfield playername 0.3 [echo "renamed"] 1 0 [] "" 16
]
uitextscroll 0.5 0.15 [ // lib.cfg: a uiscroll with a slim scrollbar while the text overflows
    uitextarea notes 0.5 0.15 0 [] 1 0 [] "" 2
]
```

- `scale` is the text size (1 is the default), `limit` the most characters it takes (0 for no limit beyond 4096 on one line and 65536 in an area), and `keyfilter` the only characters it takes (empty for all), typed or pasted.
- Without `immediate` the variable is written and the on-change code runs when the player confirms, only if the text changed; with it, after every edit. A number variable keeps its value when the text isn't a number.
- `flags`: 1 masks the text (shown as `*`, no copy or cut), 2 lets Tab indent in a text area, 4 stops a text area wrapping (it scrolls sideways instead), 8 makes a text area one line wrapped across its rows, where Enter confirms.
- Clicking a field gives it the keyboard wherever the mouse then goes. Enter confirms a line (Ctrl+Enter in a text area, where Enter starts a new line), Esc puts a line back as it was (a text area keeps its text), and a click anywhere else, Tab, or the window closing confirms. Tab and Shift+Tab move between the fields of a window.
- Editing: Shift with the arrows, Home, End or a click selects; double and triple click select a word and a line; Ctrl+A, C, X, V, Z and Y (or Shift+Z) select all, copy, cut, paste, undo and redo; Ctrl with the arrows, Backspace or Delete works by word. On macOS the shortcuts use Cmd and word movement uses Alt.
- Inside its children: `uitextfieldisfocus`, `uitextfieldsetfocus`, `uitextfieldresume` (takes the keyboard like `uitextfieldsetfocus`, carrying on with the text and caret of another field of the same variable that has it or went while it did), `uitextfieldsetfocusable <0/1>`, `uitextfieldgetcount` (characters while focused, -1 otherwise), `uitextfieldended` (how the field let go of the keyboard, given only in the build after it did: 1 by Enter, 2 by Esc, 3 any other way such as a click elsewhere or Tab; 0 otherwise), `uitextfieldselectall`, `uitextfieldselcolour <colour>` and `uitextfieldcaretcolour <colour>`. `uifocus?`, `uifocus+?` and `uianyfocus` test focus from around it. `uitextfieldkeep 1` in anything around it, such as a panel with a scroll bar beside the field, leaves the field with the keyboard when that is clicked, rather than ending it; a click outside it ends the field and goes no further than the UI, so it doesn't also shoot, edit or join the match, and nor does the wheel while the field has the keyboard. `uitextcaretblink` is how long the caret stays on and off in milliseconds (0 keeps it solid).
- `uitextfieldwidth <characters> <scale>` and `uitextfieldheight <rows> <scale>` (lib.cfg) give the size that shows a number of characters or rows.
- `uiconsolefield <minw> <scale> [children]` is the console's line (config/ui/console.cfg): a one-line text field wrapped across rows, over the console's own text rather than a variable. It takes the keyboard while the console is open and nothing else can take it then; the console handles Enter, Esc, Up, Down and Tab itself. `consolebuf` and `consolepos` read its text and cursor, and `consoleidname` the known command or variable the cursor is in, for the usage hint (`""` when there isn't one).

### Search and Filtering
```cubescript
// Search functionality
// getvarinfo <index, -1 for the count> <types> <notypes> <flags> <noflags> <search> <searchtype> [changed only]
ui_gameui_variables_search = [
    searchstr = (concatword "*" $gameui_variables_query "*")
    numvars = (getvarinfo -1 $gameui_variables_types 0 $idfbitpersist 0 $searchstr 3 $gameui_variables_changed)
    
    if (> $numvars 0) [
        echo (concatword "Found " $numvars " matching variables")
    ] [
        echo "No variables found matching search criteria"
    ]
]

// Filter by type with bitwise operations
filtervariablesbytype = [
    types = $arg1  // Bitfield of desired types
    count = 0
    
    // Check each variable type bit
    if (& $types (<< 1 $ididxvar)) [
        echo "Including integer variables"
        count = (+ $count 1)
    ]
    if (& $types (<< 1 $ididxfvar)) [
        echo "Including float variables"
        count = (+ $count 1)
    ]
    if (& $types (<< 1 $ididxsvar)) [
        echo "Including string variables"
        count = (+ $count 1)
    ]
    
    result $count
]
```

## Game Logic Integration

### Player State Management
```cubescript
// Weapon switching logic
switchweapon = [
    newweap = $arg1
    if (&& (>= $newweap 0) (< $newweap $W_MAX)) [
        if (> (ammoclip $newweap) 0) [
            weapon $newweap
            echo (concatword "Switched to " (at $W_NAMES $newweap))
        ] [
            echo "No ammo for that weapon"
        ]
    ] [
        echo "Invalid weapon"
    ]
]
```

## Performance and Best Practices

### Efficient Code Patterns
```cubescript
// Cache frequently used values
initcache = [
    weaponnames = $W_NAMES
]

getcachedweaponname = [
    if (&& (>= $arg1 0) (< $arg1 (listlen $weaponnames))) [
        result (at $weaponnames $arg1)
    ] [
        result "unknown"
    ]
]

// Avoid repeated expensive operations
optimizedloop = [
    maxval = (listlen $items)  // Cache the length
    loop i $maxval [
        item = (at $items $i)  // Cache the item reference
        // Process item...
    ]
]
```

### Error Handling
```cubescript
// Safe operations with validation
safeat = [
    list = $arg1
    index = $arg2
    
    if (&& (>= $index 0) (< $index (listlen $list))) [
        result (at $list $index)
    ] [
        echo (concatword "Index " $index " out of bounds for list of length " (listlen $list))
        result ""
    ]
]

// Input validation
validateinput = [
    value = $arg1
    minval = $arg2
    maxval = $arg3
    
    if (&& (>= $value $minval) (<= $value $maxval)) [
        result 1
    ] [
        echo (concatword "Value " $value " must be between " $minval " and " $maxval)
        result 0
    ]
]
```

### Errors and the script trace
When CubeScript fails, the error is followed by an indented line, the script trace, saying where it happened:

```
Unknown command: nosuchcmd
  in maps_menu on-show > mapsel_refresh > mapsel_row (config/ui/maps.cfg:212)
Unknown command: backgroundmenushift
  at init.cfg:1
Unknown command: nosuchbind
  in bind F9
```

It has up to three parts:

- **Script origin**: what started the code running. `loading <file>` for a file being executed, the UI's name for its
  build, with `on-show`, `on-hide`, `visible test`, `force test` or `on-change` for those actions, or the state
  command that ran it (`uirelease`, `uihover` and so on), `bind <key>` for a key bind, `console` for something typed
  in the console, `timer, from <origin>` for a `sleep` body, naming whatever scheduled it, `event <name>` for an
  `onevent` callback, `map <hook>` for a map's hook alias such as `on_update`, `web route <pattern>` and `web callback`
  for the Web API, `server command <name>` for a command run on the server, and `command line` for `-x`.
- **Alias chain**: the aliases it was running inside, outermost first. Past `dbgalias` aliases only the outermost and
  the innermost ones are shown, with `..` between them.
- **Position**: the file and line of the statement. Errors while a file loads always have one. Elsewhere it needs
  `dbgscriptlines 1`; without it, the innermost alias a file defined gives where it was defined instead
  (`defined at config/ui/maps.cfg:198`). Aliases and UIs defined while a file loads remember where, so with
  `dbgscriptlines 1` code inside them has a position too, counted from where they were defined. Code built from
  strings while the game runs (`format`, `concat`, a `sleep` or bind body) has none; the nearest code calling it that
  has one is given instead.

Errors printed by commands themselves (`Could not read <file>` and the like), the sandbox's refusals of map script, and
warnings that script causes (a UI command used inside the wrong kind of element, a missing grass shape, a texture
redirect that drops something) get the trace too, except when it would be the same as the one just printed. A shader is
compiled long after the config that defined it ran, so its `GLSL ERROR` names where it was defined instead:
`GLSL ERROR (FS:name), defined at config/glsl/foo.cfg:120`. A shader defined by an alias such as `lazyshader` or
`worldshader` names the line inside the alias and the file's line that called it:
`defined at config/glsl/shared.cfg:2, from config/glsl/blur.cfg:40`. When an error and its trace repeat, they are printed once, and a second
later the error is printed again with `(repeated N times)`; errors that take turns are each counted. After that it is
printed in full again the next time it happens, so an error that keeps happening shows about once a second. Parse errors such as `Missing "]"` name
the file and line in their trace like any other error, when the text came from a file.

| Variable | Default | Meaning |
|---|---|---|
| `dbgscript` | 1 | 0 prints errors without a trace, 1 on one line, 2 with each alias on a line of its own |
| `dbgalias` | 20 | How many aliases of the chain to show |
| `dbgscriptlines` | 0 | 1 notes the line of each statement as code runs, so errors outside file loading name it; not saved |

`nodebug [ code ]` runs code without printing its errors at all, which suits looking something up that may not exist.

Finding a position costs nothing until an error is printed: the compiled code keeps a table of statement lines that is
read only then. What it does cost is noting, at each command call, alias call and variable write, how far the code got,
about 1.5% more instructions in a menu frame. So that is only done while a file loads and with `dbgscriptlines 1`: when
an error has no line, turn it on and make the error happen again.
