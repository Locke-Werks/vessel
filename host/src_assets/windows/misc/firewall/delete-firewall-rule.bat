@echo off

set RULE_NAME=Vessel

rem Delete the rule
netsh advfirewall firewall delete rule name=%RULE_NAME%
