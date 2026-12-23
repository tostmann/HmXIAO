#!/bin/tclsh
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Dirk Tostmann
#
# Schnittstelle der Bedienseite.  Aufruf: POST api.cgi?sid=@…@&do=BEFEHL,
# weitere Angaben als Formular; die Antwort ist JSON.  Nur für angemeldete
# Benutzer mit Administratorrechten.

load tclrega.so

set BASE   /usr/local/addons/hmxiao
set PROG   $BASE/hmxiao
set RC     /usr/local/etc/config/rc.d/hmxiao
set CONF   /usr/local/etc/config/hmxiao.conf
set TARGET /usr/local/etc/config/hb_rf_eth
set TASK   /var/run/hmxiao.task

# Ein- und Ausgabe sind Bytes; Netznamen können alles enthalten.
fconfigure stdin  -translation binary
fconfigure stdout -translation binary

proc reply {json {status "200 OK"}} {
  puts -nonewline "Status: $status\r\n"
  puts -nonewline "Content-Type: application/json; charset=utf-8\r\n"
  puts -nonewline "Cache-Control: no-store\r\n\r\n$json"
  exit 0
}

proc jstr {s} {
  set out ""
  foreach c [split $s ""] {
    scan $c %c n
    if {$c eq "\"" || $c eq "\\"} {
      append out "\\$c"
    } elseif {$n < 32} {
      append out [format "\\u%04x" $n]
    } else {
      append out $c
    }
  }
  return "\"$out\""
}

proc refuse {msg {status "200 OK"}} {
  reply "{\"ok\":false,\"error\":[jstr $msg]}" $status
}

# Formularangaben in das Feld param; %XX wird zum Byte XX
proc parse_form {data} {
  global param
  foreach pair [split $data &] {
    set i [string first = $pair]
    if {$i < 1} continue
    set v [string map {+ " " \\ \\\\} [string range $pair [expr {$i + 1}] end]]
    regsub -all -nocase {%([0-9a-f]{2})} $v {\\u00\1} v
    set param([string range $pair 0 [expr {$i - 1}]]) [subst -nocommands -novariables $v]
  }
}

# Kein expr mit "?:" hier: Es machte aus dem Passwort 00123456 die Zahl 42798.
proc field {name} {
  global param
  if {[info exists param($name)]} { return $param($name) }
  return ""
}

# Angabe, die an ein anderes Programm geht.  exec und open deuten Zeichen wie
# ">" und "|" auch innerhalb eines Arguments, deshalb kommt nur durch, was passt.
proc checked {name pattern msg} {
  set v [field $name]
  if {![regexp $pattern $v]} { refuse $msg "400 Bad Request" }
  return $v
}

proc serial {{name serial}} {
  return [checked $name {^([0-9A-F]{2}:){5}[0-9A-F]{2}$} "invalid serial number"]
}

proc is_admin {sid} {
  if {![regexp {^@([0-9A-Za-z]{10})@$} $sid -> id]} { return 0 }
  if {[catch {array set r [rega_script "string s = system.GetSessionVarStr(\"$id\");"]}]} { return 0 }
  # Kennung;Rechte;Name;…
  if {![info exists r(s)] || ![regexp {^[0-9]+;([0-9]+);} $r(s) -> level]} { return 0 }
  return [expr {$level >= 8}]
}

proc first_line {file} {
  set line ""
  catch {
    set f [open $file r]
    gets $f line
    close $f
  }
  return [string trim $line]
}

# Dateien der Form NAME=WERT, Werte auch in Anführungszeichen
proc read_values {file} {
  set out {}
  catch {
    set f [open $file r]
    foreach line [split [read $f] "\n"] {
      if {[regexp {^([A-Z0-9_]+)=(.*)$} $line -> k v]} { lappend out $k [string trim $v "'\""] }
    }
    close $f
  }
  return $out
}

# Hilfsprogramm aufrufen; es antwortet mit einer Zeile JSON
proc tool {input args} {
  global PROG
  set out ""
  catch {
    set p [open |[concat [list $PROG] $args [list 2>/dev/null]] r+]
    fconfigure $p -translation binary
    puts -nonewline $p $input
    chan close $p write
    set out [string trim [read $p]]
    close $p
  }
  if {[string index $out 0] ne "\{"} {
    set out "{\"ok\":false,\"error\":\"the helper program does not run\"}"
  }
  return $out
}

proc image {} {
  global BASE
  return [lindex [lsort [glob -nocomplain $BASE/firmware/HmXIAO-*.bin]] end]
}

proc do_state {} {
  global BASE CONF TARGET
  array set c {MODE off SERIAL "" HOST ""}
  array set c [read_values $CONF]
  array set h {HM_HOST "" HM_HMRF_DEV "" HM_HMRF_DEVTYPE "" HM_HMRF_VERSION "" HM_HMIP_DEV "" HM_HMIP_DEVTYPE "" HM_HMIP_VERSION ""}
  array set h [read_values /var/hm_mode]
  set out "{\"ok\":true"
  append out ",\"version\":[jstr [first_line $BASE/VERSION]]"
  append out ",\"mode\":[jstr $c(MODE)],\"serial\":[jstr $c(SERIAL)],\"host\":[jstr $c(HOST)]"
  append out ",\"target\":[jstr [first_line $TARGET]]"
  append out ",\"connected\":[expr {[first_line /sys/class/hb-rf-eth/hb-rf-eth/is_connected] eq "1"}]"
  append out ",\"active\":[file exists /var/run/hmxiao.active]"
  append out ",\"changed\":[file exists /var/run/hmxiao.changed]"
  append out ",\"container\":[regexp {^(oci|lxc)} $h(HM_HOST)]"
  append out ",\"hmrf\":[jstr $h(HM_HMRF_DEV)],\"hmrf_type\":[jstr $h(HM_HMRF_DEVTYPE)],\"hmrf_version\":[jstr $h(HM_HMRF_VERSION)]"
  append out ",\"hmip\":[jstr $h(HM_HMIP_DEV)],\"hmip_type\":[jstr $h(HM_HMIP_DEVTYPE)],\"hmip_version\":[jstr $h(HM_HMIP_VERSION)]"
  append out ",\"image\":[tool "" image [image]]"
  append out ",\"list\":[tool "" list]"
  append out ",\"service\":[tool "" status]"
  append out ",\"task\":[task]}"
  reply $out
}

# Stand des Flash-Vorgangs: die letzte Zeile seiner Ausgabe
proc task {} {
  global PROG TASK
  if {[catch {
    set f [open $TASK r]
    set last [lindex [split [string trim [read $f]] "\n"] end]
    close $f
  }]} { return null }
  if {[string index $last 0] ne "\{"} { set last "{}" }
  set running 0
  # Nach einem Update des AddOns steht hinter dem Pfad " (deleted)"
  catch { set running [string match "$PROG*" [file readlink /proc/[first_line $TASK.pid]/exe]] }
  return "{\"running\":$running,\"last\":$last}"
}

proc do_flash {} {
  global PROG TASK
  if {[string match "*\"running\":1*" [task]]} { refuse "the firmware is already being installed" }
  set cmd [list $PROG flash -s [serial]]
  if {[field erase] eq "1"} { lappend cmd -e }
  lappend cmd [image]
  set pid [exec {*}$cmd > $TASK 2> /dev/null < /dev/null &]
  set f [open $TASK.pid w]
  puts $f $pid
  close $f
  reply "{\"ok\":true}"
}

proc do_mode {} {
  global RC
  set mode [checked mode {^(off|usb|wifi)$} "unknown mode"]
  set cmd  [list $RC setup $mode]
  if {$mode eq "usb"}  { lappend cmd [serial value] }
  if {$mode eq "wifi"} { lappend cmd [checked value {^[0-9.]+$} "invalid IP address"] }
  if {[field force] eq "1"} { lappend cmd force }
  if {[catch {exec {*}$cmd 2>/dev/null} out opts]} {
    set code [lindex [dict get $opts -errorcode] 2]
    set out  [lindex [split $out "\n"] 0]
    if {$code eq "3"} { reply "{\"ok\":false,\"conflict\":[jstr $out]}" }
    refuse $out
  }
  reply "{\"ok\":true}"
}

parse_form $env(QUERY_STRING)
if {![is_admin [field sid]]} { refuse "not logged in as administrator" "403 Forbidden" }
if {$env(REQUEST_METHOD) eq "POST" && [string is integer -strict $env(CONTENT_LENGTH)] &&
    $env(CONTENT_LENGTH) > 0 && $env(CONTENT_LENGTH) <= 4096} {
  parse_form [read stdin $env(CONTENT_LENGTH)]
}

set do [field do]
if {$do eq "state"} { do_state }
if {$env(REQUEST_METHOD) ne "POST"} { refuse "use POST" "405 Method Not Allowed" }
switch -exact -- $do {
  info   { reply [tool "" info -s [serial]] }
  scan   { reply [tool "" scan -s [serial]] }
  wifi   { reply [tool "[field ssid]\0[field psk]" wifi -s [serial]] }
  flash  { do_flash }
  mode   { do_mode }
  reboot {
    exec /sbin/reboot -d 2 > /dev/null 2> /dev/null &
    reply "{\"ok\":true}"
  }
}
refuse "unknown command" "400 Bad Request"
