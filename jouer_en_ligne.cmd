@echo off
rem Ouvre le jeu aux joueurs distants (voir jouer_en_ligne.ps1).
rem Un double-clic sur ce fichier suffit.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0jouer_en_ligne.ps1"
