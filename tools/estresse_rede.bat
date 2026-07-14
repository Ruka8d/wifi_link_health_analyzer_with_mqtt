@echo off
REM ============================================================================
REM estresse_rede.bat - Gera trafego na rede WiFi para a ESP32 (em SNIFFER_WIFI)
REM MOSTRAR efeito REAL nas metricas. Rode numa maquina Windows ASSOCIADA a MESMA
REM rede WiFi (mesmo AP/canal) da ESP32.
REM
REM O QUE FAZ:
REM   (1) Varredura: pinga cada host -> dispositivos respondem -> MUITOS MACs na
REM       lista de dispositivos do sniffer.
REM   (2) Flood de broadcast (pacotes grandes, varios em paralelo) -> sobe
REM       quadros/s e CONGESTIONA -> colisoes -> erros de FCS REAIS.
REM   NAO injeta "FCS ruim sob demanda" (o FCS e' calculado em hardware; erros de
REM   FCS vem de colisao/interferencia, que o congestionamento provoca).
REM
REM Uso:  estresse_rede.bat [octeto] [duracao_s]
REM   estresse_rede.bat 0       (rede 192.168.0.x - cabo/TP-Link, 30s)
REM   estresse_rede.bat 1 60    (rede 192.168.1.x - WiFi, 60s)
REM   (tambem aceita prefixo completo: estresse_rede.bat 10.0.5)
REM ============================================================================
setlocal
set "OCT=%~1"
if "%OCT%"=="" set "OCT=1"
set "DUR=%~2"
if "%DUR%"=="" set "DUR=30"
REM Se o argumento tem ".", e' prefixo completo; senao monta 192.168.<octeto>.
echo %OCT%| find "." >nul
if errorlevel 1 ( set "PREFIX=192.168.%OCT%" ) else ( set "PREFIX=%OCT%" )

echo Sub-rede %PREFIX%.0/24   broadcast %PREFIX%.255   duracao %DUR%s
echo (a ESP32 deve estar em SNIFFER_WIFI, na MESMA rede)

echo [1] Varredura da sub-rede (popula a lista de devices)...
for /L %%i in (1,1,254) do start "" /b ping -n 1 -w 200 %PREFIX%.%%i >nul 2>&1

echo [2] Flood de broadcast por ~%DUR%s (LIMITADO: cada fluxo se encerra sozinho)...
REM 'ping -n %DUR%' envia um numero fixo de pacotes (~1/s) e SAI sozinho.
REM Sem '-t' (infinito): fechar a janela nao deixa nenhum ping orfao.
for /L %%j in (1,1,8) do start "" /b ping -n %DUR% -w 200 -l 65500 %PREFIX%.255 >nul 2>&1

echo Pode fechar esta janela a qualquer momento - os pings terminam sozinhos.
timeout /t %DUR% >nul
REM Limpeza de seguranca (caso algum fluxo ainda esteja rodando):
taskkill /im PING.EXE /f >nul 2>&1
echo Fim. No dashboard: quadros/s e dispositivos subiram; com congestionamento,
echo a taxa de erro de FCS aumenta e o LED azul pisca.
endlocal
