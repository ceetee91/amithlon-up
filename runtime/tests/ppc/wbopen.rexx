/* Opens an icon as Workbench does on a double click, once Workbench is up:
 *   rx wbopen.rexx DRAWER NAME      (DRAWER without a trailing slash)
 * For programs that read their tooltypes only when Workbench starts them
 * (tests/ppc: the MKD demo). Needs RexxMast and Workbench's ARexx port. */
options results
parse arg drawer name
do i = 1 to 120 until show('P', 'WORKBENCH')
    address command 'Wait 1'
end
address command 'Wait 5'
address WORKBENCH
'WINDOW "'drawer'" OPEN'
say 'wbopen: window' drawer 'rc' rc
'ICON WINDOW "'drawer'" NAMES "'name'" OPEN'
say 'wbopen: icon' name 'rc' rc
if rc ~= 0 then do
    'FAULT' rc
    say 'wbopen:' result
end
