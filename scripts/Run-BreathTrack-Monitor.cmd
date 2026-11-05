@echo off
title BreathTrack Live Sensor Monitor
powershell.exe -NoExit -ExecutionPolicy Bypass -File "%~dp0monitor-hub-live.ps1"
powershell.exe -ExecutionPolicy Bypass -File "D:\OneDrive - Nani Verladetechnik GmbH & Co. KG\Dokumente\ChatGPT\AMS BreathTrack\scripts\monitor-hub-live.ps1"
