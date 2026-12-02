/**
 * ============================================================================
 * INSTITUTO FEDERAL DO SUL DE MINAS GERAIS (IFSULDEMINAS)
 * Disciplina: Tópicos Especiais
 * Professor Responsável: João Paulo de Toledo Gomes
 *
 * PROJETO FINAL: Sistema Inteligente de Iluminação — Smart Light ("Apaga aí pô")
 * Equipe 03: Davi Miranda, Kaique Gabriel, Pedro Costa (Pedro Faria)
 *
 * DESCRIÇÃO DO FIRMWARE:
 * Firmware embarcado para microcontrolador ESP32 responsável pelo controle
 * automático e remoto de iluminação utilizando sensor de luminosidade (LDR),
 * sensor de presença infravermelho passivo (PIR) e módulo relé eletromecânico.
 *
 * FUNCIONALIDADES IMPLEMENTADAS:
 * 1. Leitura analógica de luminosidade (GPIO 34 - ADC1_CH6) e digital de
 *    movimento (GPIO 27 - Sensor PIR HC-SR501).
 * 2. Acionamento sincronizado de Módulo Relé (GPIO 26) e LED de status (GPIO 25).
 * 3. Operação em dois modos:
 *    - Modo Automático: aciona a carga apenas quando há ambiente escuro
 *      (leitura ADC < 1800) E presença detectada simultaneamente.
 *    - Modo Manual (Override via MQTT): permite ligar ("ON"), desligar ("OFF")
 *      ou retornar ao modo automático ("AUTO") remotamente.
 * 4. Conectividade Wi-Fi resiliente em modo híbrido (WIFI_AP_STA): conexão
 *    à rede local com reconexão não-bloqueante via millis() e ponto de acesso
 *    próprio de emergência (SoftAP "ESP32_AULA").
 * 5. Servidor Web Embarcado (HTTP Porta 80) com atualização dinâmica via JSON
 *    a cada 500 ms (rotas "/" e "/dados") e terminal de logs em tempo real
 *    com buffer circular de 8000 caracteres na RAM (rotas "/logs" e "/logdados").
 * 6. Cliente MQTT com publicação periódica de telemetria a cada 2 segundos e
 *    assinatura do tópico de comando para integração com o Node-RED Dashboard 2.0.
 *
 * BIBLIOTECAS UTILIZADAS:
 * - <WiFi.h>              (Nativa do pacote oficial Espressif ESP32 para Arduino)
 * - <WebServer.h>         (Nativa do pacote oficial Espressif ESP32 para Arduino)
 * - <ArduinoMqttClient.h> (Biblioteca oficial Arduino para protocolo MQTT)
 * ============================================================================
 */

#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoMqttClient.h>

// Instância do Servidor Web HTTP na porta padrão 80
WebServer server(80);

// ======================================================
// MAPEAMENTO DE PINOS (HARDWARE ESP32)
// ======================================================
// Nota técnica: O GPIO 34 pertence ao ADC1, evitando conflitos de hardware
// com o driver Wi-Fi (que compartilha recursos com o bloco ADC2).
const int PINO_LDR  = 34; // Entrada Analógica (ADC1_CH6: 0 a 4095 - 12 bits)
const int PINO_PIR  = 27; // Entrada Digital (HIGH = movimento detectado)
const int PINO_RELE = 26; // Saída Digital para acionamento do Módulo Relé
const int PINO_LED  = 25; // Saída Digital para LED indicador local de status

// ======================================================
// CONFIGURAÇÃO E CALIBRAÇÃO DO SENSOR LDR
// ======================================================
// Leituras abaixo de 1800 classificam o ambiente como ESCURO
// (Em testes de bancada: escuro ~136 a 217 | claro ~3822 a 4095)
int limiteEscuro = 1800;

// ======================================================
// CONFIGURAÇÃO DO WI-FI (MODO DUAL STA + SOFTAP)
// ======================================================
// Obs.: Substitua pelas credenciais da rede local antes de gravar no ESP32
const char* ssid  = "CanastraLab-AP";
const char* senha = "********"; // Credencial omitida na documentação final

unsigned long ultimaTentativaWiFi = 0;
const unsigned long intervaloReconexao = 5000; // Tentativa a cada 5 segundos
bool wifiEstavaConectado = false;

// ======================================================
// CONFIGURAÇÃO MQTT (EQUIPE 03 - "Apaga aí pô")
// ======================================================
WiFiClient wifiClient;
MqttClient mqttClient(wifiClient);

const char broker[]      = "10.13.30.12";
const int  portaMQTT     = 1883;
const char mqttUsuario[] = "esp32";
const char mqttSenha[]   = "********"; // Credencial omitida na documentação final

// Tópicos MQTT Padronizados - Equipe 03
const char topicoLuminosidade[] = "canastralab/apagaaipo/luminosidade";
const char topicoPresenca[]     = "canastralab/apagaaipo/presenca";
const char topicoStatusLed[]    = "canastralab/apagaaipo/iluminacao/status";
const char topicoComandoLed[]   = "canastralab/apagaaipo/iluminacao/comando";

// Temporizador não-bloqueante para publicações MQTT (intervalo de 2000 ms)
unsigned long ultimoPublishMQTT = 0;

// ======================================================
// VARIÁVEIS DE ESTADO DO SISTEMA
// ======================================================
int  valorLDRAtual   = 0;
int  presencaAtual   = LOW;
bool estaEscuroAtual = false;
bool luzLigadaAtual  = false;

// Variáveis de controle para sobrescrita manual (Override) via Node-RED/MQTT
bool modoManual      = false;
bool estadoManualLed = false;

// ======================================================
// SISTEMA DE LOGS COM BUFFER CIRCULAR EM RAM
// ======================================================
String logSistema = "";
const int LIMITE_LOG = 8000; // Limite máximo de caracteres para proteger a RAM

void registrarLog(String mensagem) {
  String linha = "[";
  linha += String(millis() / 1000);
  linha += "s] ";
  linha += mensagem;

  Serial.println(linha);

  logSistema += linha;
  logSistema += "\n";

  // Remove registros antigos caso ultrapasse o limite de 8000 caracteres
  if (logSistema.length() > LIMITE_LOG) {
    int excesso = logSistema.length() - LIMITE_LOG;
    logSistema.remove(0, excesso);
  }
}

// ======================================================
// VERIFICAÇÃO E RECUPERAÇÃO NÃO-BLOQUEANTE DO WI-FI
// ======================================================
void verificarWiFi() {
  bool conectado = WiFi.status() == WL_CONNECTED;

  if (conectado) {
    if (!wifiEstavaConectado) {
      registrarLog(String("Wi-Fi conectado | IP: ") + WiFi.localIP().toString());
    }
    wifiEstavaConectado = true;
    return;
  }

  if (wifiEstavaConectado) {
    registrarLog("ATENCAO: conexao Wi-Fi perdida!");
    wifiEstavaConectado = false;
  }

  if (millis() - ultimaTentativaWiFi >= intervaloReconexao) {
    ultimaTentativaWiFi = millis();
    registrarLog("Tentando reconectar ao Wi-Fi...");
    WiFi.reconnect();
  }
}

// ======================================================
// CALLBACK E CONEXÃO DO CLIENTE MQTT
// ======================================================
void onMqttMessage(int messageSize) {
  String mensagem = "";
  while (mqttClient.available()) {
    mensagem += (char)mqttClient.read();
  }

  mensagem.trim(); // Remove espaços ou quebras de linha acidentais
  registrarLog("Comando MQTT recebido: " + mensagem);

  if (mensagem == "ON") {
    modoManual = true;
    estadoManualLed = true;
    registrarLog("Modo manual ativado: LUZ LIGADA");
  } else if (mensagem == "OFF") {
    modoManual = true;
    estadoManualLed = false;
    registrarLog("Modo manual ativado: LUZ DESLIGADA");
  } else if (mensagem == "AUTO") {
    modoManual = false;
    registrarLog("Modo automatico retomado (Sensores LDR/PIR)");
  }
}

void conectarMQTT() {
  mqttClient.setUsernamePassword(mqttUsuario, mqttSenha);
  registrarLog("Conectando ao broker MQTT...");

  if (!mqttClient.connect(broker, portaMQTT)) {
    registrarLog("Falha na conexao MQTT! Codigo: " + String(mqttClient.connectError()));
  } else {
    registrarLog("MQTT conectado com sucesso!");
    // Registra a função de callback e assina o tópico de comando
    mqttClient.onMessage(onMqttMessage);
    mqttClient.subscribe(topicoComandoLed);
    registrarLog(String("Inscrito no topico: ") + topicoComandoLed);
  }
}

// ======================================================
// SERVIDOR WEB EMBARCADO — PÁGINA PRINCIPAL (Rota "/")
// ======================================================
void paginaInicial() {
  String pagina = R"rawliteral(
  <!DOCTYPE html>
  <html lang="pt-BR">
  <head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>Smart Light | ESP32</title>
    <style>
    * { box-sizing: border-box; margin: 0; padding: 0; }
    body { font-family: Arial, Helvetica, sans-serif; background: #0b1120; color: #e5e7eb; min-height: 100vh; }
    header { background: #111827; border-bottom: 1px solid #1f2937; padding: 25px; text-align: center; }
    .logo { font-size: 35px; margin-bottom: 6px; }
    header h1 { font-size: 26px; color: #ffffff; margin-bottom: 5px; }
    header p { color: #9ca3af; font-size: 14px; }
    .container { width: 92%; max-width: 900px; margin: 30px auto; }
    .titulo-secao { font-size: 13px; color: #9ca3af; text-transform: uppercase; letter-spacing: 1.3px; margin-bottom: 12px; }
    .grid { display: grid; grid-template-columns: repeat(2, 1fr); gap: 16px; }
    .card { background: #111827; border: 1px solid #1f2937; border-radius: 16px; padding: 22px; transition: 0.2s; }
    .card:hover { transform: translateY(-2px); border-color: #374151; }
    .card-topo { display: flex; align-items: center; justify-content: space-between; margin-bottom: 18px; }
    .card-titulo { color: #9ca3af; font-size: 13px; font-weight: bold; letter-spacing: 0.5px; }
    .icone { width: 44px; height: 44px; border-radius: 12px; display: flex; align-items: center; justify-content: center; font-size: 22px; background: #1f2937; transition: 0.3s; }
    .valor { font-size: 30px; font-weight: bold; color: white; margin-bottom: 7px; }
    .descricao { color: #9ca3af; font-size: 14px; }
    .status { display: inline-flex; align-items: center; gap: 9px; font-weight: bold; }
    .bolinha { width: 11px; height: 11px; border-radius: 50%; background: #6b7280; }
    .verde { background: #22c55e; box-shadow: 0 0 10px rgba(34,197,94,0.7); }
    .vermelho { background: #ef4444; box-shadow: 0 0 10px rgba(239,68,68,0.6); }
    .amarelo { background: #facc15; box-shadow: 0 0 10px rgba(250,204,21,0.6); }
    .lampada-ligada { color: #facc15; text-shadow: 0 0 15px rgba(250,204,21,0.35); }
    .lampada-desligada { color: #9ca3af; }
    .wifi-card { margin-top: 16px; }
    .wifi-info { display: grid; grid-template-columns: repeat(3, 1fr); gap: 10px; margin-top: 15px; }
    .wifi-item { background: #0b1120; border: 1px solid #1f2937; border-radius: 10px; padding: 13px; }
    .wifi-item span { display: block; color: #6b7280; font-size: 10px; margin-bottom: 6px; text-transform: uppercase; letter-spacing: 0.5px; }
    .wifi-item strong { font-size: 14px; color: #e5e7eb; }
    .acoes { margin-top: 22px; }
    .botao { display: flex; align-items: center; justify-content: center; gap: 9px; width: 100%; padding: 15px; background: #22c55e; color: #052e16; font-weight: bold; font-size: 15px; text-decoration: none; border-radius: 12px; transition: 0.2s; }
    .botao:hover { background: #4ade80; transform: translateY(-1px); }
    footer { text-align: center; color: #4b5563; font-size: 12px; margin: 35px 0 20px 0; }
    @media (max-width: 650px) {
      .grid { grid-template-columns: 1fr; }
      .wifi-info { grid-template-columns: 1fr; }
      .container { margin-top: 20px; }
      .valor { font-size: 27px; }
    }
    </style>
  </head>
  <body>
    <header>
      <div class="logo">💡</div>
      <h1>Smart Light</h1>
      <p>Sistema Inteligente de Iluminação • ESP32</p>
    </header>
    <div class="container">
      <div class="titulo-secao">Monitoramento em tempo real</div>
      <div class="grid">
        <div class="card">
          <div class="card-topo">
            <div class="card-titulo">LUMINOSIDADE</div>
            <div class="icone">☀️</div>
          </div>
          <div class="valor" id="ldr">--</div>
          <div class="descricao" id="ambiente">Carregando...</div>
        </div>
        <div class="card">
          <div class="card-topo">
            <div class="card-titulo">SENSOR DE PRESENÇA</div>
            <div class="icone">👤</div>
          </div>
          <div class="valor">
            <span class="status">
              <span class="bolinha" id="bolinhaPresenca"></span>
              <span id="presenca">--</span>
            </span>
          </div>
          <div class="descricao">Sensor PIR</div>
        </div>
        <div class="card">
          <div class="card-topo">
            <div class="card-titulo">ILUMINAÇÃO</div>
            <div class="icone" id="iconeLampada">💡</div>
          </div>
          <div class="valor" id="luz">--</div>
          <div class="descricao">Acionamento automático</div>
        </div>
        <div class="card">
          <div class="card-topo">
            <div class="card-titulo">SISTEMA</div>
            <div class="icone">⚙️</div>
          </div>
          <div class="valor">
            <span class="status">
              <span class="bolinha verde"></span>
              ATIVO
            </span>
          </div>
          <div class="descricao">ESP32 em funcionamento</div>
        </div>
      </div>
      <div class="card wifi-card">
        <div class="card-topo">
          <div class="card-titulo">CONECTIVIDADE</div>
          <div class="icone">📡</div>
        </div>
        <div class="valor">
          <span class="status">
            <span class="bolinha" id="bolinhaWifi"></span>
            <span id="statusWifi">--</span>
          </span>
        </div>
        <div class="wifi-info">
          <div class="wifi-item">
            <span>IP da rede</span>
            <strong id="ip">--</strong>
          </div>
          <div class="wifi-item">
            <span>IP de emergência</span>
            <strong id="apip">--</strong>
          </div>
          <div class="wifi-item">
            <span>Força do sinal</span>
            <strong id="rssi">--</strong>
          </div>
        </div>
      </div>
      <div class="acoes">
        <a href="/logs" class="botao">📋 Abrir registro do sistema</a>
      </div>
    </div>
    <footer>Smart Light • Sistema de Automação com ESP32</footer>
    <script>
      function atualizarDados() {
        fetch("/dados?t=" + Date.now(), { cache: "no-store" })
          .then(response => response.json())
          .then(dados => {
            document.getElementById("ldr").innerHTML = dados.ldr;
            document.getElementById("ambiente").innerHTML = dados.escuro ? "🌙 Ambiente escuro" : "☀️ Ambiente claro";
            if (dados.presenca == 1) {
              document.getElementById("presenca").innerHTML = "DETECTADA";
              document.getElementById("bolinhaPresenca").className = "bolinha verde";
            } else {
              document.getElementById("presenca").innerHTML = "NÃO DETECTADA";
              document.getElementById("bolinhaPresenca").className = "bolinha vermelho";
            }
            if (dados.luz == 1) {
              document.getElementById("luz").innerHTML = "LIGADA";
              document.getElementById("luz").className = "valor lampada-ligada";
              document.getElementById("iconeLampada").style.background = "rgba(250,204,21,0.18)";
            } else {
              document.getElementById("luz").innerHTML = "DESLIGADA";
              document.getElementById("luz").className = "valor lampada-desligada";
              document.getElementById("iconeLampada").style.background = "#1f2937";
            }
            if (dados.wifi) {
              document.getElementById("statusWifi").innerHTML = "CONECTADO";
              document.getElementById("bolinhaWifi").className = "bolinha verde";
            } else {
              document.getElementById("statusWifi").innerHTML = "DESCONECTADO";
              document.getElementById("bolinhaWifi").className = "bolinha vermelho";
            }
            document.getElementById("ip").innerHTML = dados.ip;
            document.getElementById("apip").innerHTML = dados.apip;
            document.getElementById("rssi").innerHTML = dados.rssi + " dBm";
          })
          .catch(erro => {
            document.getElementById("statusWifi").innerHTML = "SEM RESPOSTA";
            document.getElementById("bolinhaWifi").className = "bolinha vermelho";
          });
      }
      atualizarDados();
      setInterval(atualizarDados, 500);
    </script>
  </body>
  </html>
  )rawliteral";

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/html; charset=UTF-8", pagina);
}

// ======================================================
// SERVIDOR WEB EMBARCADO — API JSON (Rota "/dados")
// ======================================================
void enviarDados() {
  String json = "{";
  json += "\"ldr\":" + String(valorLDRAtual) + ",";
  json += "\"presenca\":" + String(presencaAtual) + ",";
  json += "\"escuro\":" + String(estaEscuroAtual ? "true" : "false") + ",";
  json += "\"luz\":" + String(luzLigadaAtual ? "1" : "0") + ",";
  json += "\"wifi\":" + String(WiFi.status() == WL_CONNECTED ? "true" : "false") + ",";
  json += "\"ip\":\"" + (WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : "Sem conexao") + "\",";
  json += "\"apip\":\"" + WiFi.softAPIP().toString() + "\",";
  json += "\"rssi\":" + (WiFi.status() == WL_CONNECTED ? String(WiFi.RSSI()) : "0");
  json += "}";

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

// ======================================================
// SERVIDOR WEB EMBARCADO — PÁGINA DE LOGS (Rota "/logs")
// ======================================================
void paginaLogs() {
  String pagina = R"rawliteral(
  <!DOCTYPE html>
  <html lang="pt-BR">
  <head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>Registro | Smart Light</title>
    <style>
    * { box-sizing: border-box; }
    body { margin: 0; font-family: Arial, Helvetica, sans-serif; background: #0b1120; color: #e5e7eb; }
    header { background: #111827; border-bottom: 1px solid #1f2937; padding: 24px; text-align: center; }
    .logo { font-size: 30px; }
    header h1 { margin: 6px 0; font-size: 23px; }
    header p { color: #9ca3af; margin: 0; font-size: 13px; }
    .container { width: 92%; max-width: 1000px; margin: 30px auto; }
    .topo { display: flex; align-items: center; justify-content: space-between; gap: 10px; margin-bottom: 15px; }
    .titulo { font-size: 14px; color: #9ca3af; text-transform: uppercase; letter-spacing: 1px; }
    .botao { background: #1f2937; color: white; padding: 10px 16px; border-radius: 9px; text-decoration: none; font-size: 14px; transition: 0.2s; }
    .botao:hover { background: #374151; }
    .terminal { background: #050a13; border: 1px solid #1f2937; border-radius: 14px; overflow: hidden; box-shadow: 0px 5px 20px rgba(0,0,0,0.25); }
    .terminal-topo { background: #111827; padding: 12px 15px; display: flex; align-items: center; gap: 7px; border-bottom: 1px solid #1f2937; }
    .circulo { width: 11px; height: 11px; border-radius: 50%; }
    .vermelho { background: #ef4444; }
    .amarelo { background: #facc15; }
    .verde { background: #22c55e; }
    .terminal-titulo { margin-left: 8px; color: #9ca3af; font-size: 12px; letter-spacing: 0.5px; }
    #log { color: #4ade80; font-family: Consolas, Monaco, monospace; font-size: 13px; line-height: 1.6; padding: 20px; margin: 0; height: 520px; overflow-y: auto; white-space: pre-wrap; word-break: break-word; }
    .status-atualizacao { color: #6b7280; font-size: 12px; margin-top: 10px; text-align: right; }
    footer { text-align: center; color: #4b5563; font-size: 12px; margin: 30px 0; }
    @media (max-width: 600px) {
      .topo { flex-direction: column; align-items: stretch; }
      .botao { text-align: center; }
      #log { height: 480px; font-size: 11px; }
    }
    </style>
  </head>
  <body>
    <header>
      <div class="logo">📋</div>
      <h1>Registro do Sistema</h1>
      <p>Smart Light • Monitor ESP32</p>
    </header>
    <div class="container">
      <div class="topo">
        <div class="titulo">Monitor de eventos</div>
        <a href="/" class="botao">← Voltar ao painel</a>
      </div>
      <div class="terminal">
        <div class="terminal-topo">
          <span class="circulo vermelho"></span>
          <span class="circulo amarelo"></span>
          <span class="circulo verde"></span>
          <span class="terminal-titulo">ESP32 SYSTEM LOG</span>
        </div>
        <pre id="log">Carregando registros...</pre>
      </div>
      <div class="status-atualizacao">Atualização automática a cada 1 segundo</div>
    </div>
    <footer>Smart Light • Sistema de Automação com ESP32</footer>
    <script>
      function atualizarLog() {
        fetch("/logdados?t=" + Date.now(), { cache: "no-store" })
          .then(response => response.text())
          .then(texto => {
            const campo = document.getElementById("log");
            campo.textContent = texto;
            campo.scrollTop = campo.scrollHeight;
          })
          .catch(erro => {
            document.getElementById("log").textContent = "Não foi possível obter os registros.";
          });
      }
      atualizarLog();
      setInterval(atualizarLog, 1000);
    </script>
  </body>
  </html>
  )rawliteral";

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/html; charset=UTF-8", pagina);
}

// ======================================================
// SERVIDOR WEB EMBARCADO — TEXTO DE LOGS (Rota "/logdados")
// ======================================================
void enviarLogs() {
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/plain; charset=UTF-8", logSistema);
}

// ======================================================
// ROTINA DE INICIALIZAÇÃO (SETUP)
// ======================================================
void setup() {
  Serial.begin(115200);

  // Configuração das portas digitais de entrada e saída
  pinMode(PINO_PIR, INPUT);
  pinMode(PINO_RELE, OUTPUT);
  pinMode(PINO_LED, OUTPUT);
  digitalWrite(PINO_RELE, LOW);
  digitalWrite(PINO_LED, LOW);

  // Inicialização do Wi-Fi em modo Dual (Estação + Ponto de Acesso)
  Serial.println();
  Serial.println("Conectando ao Wi-Fi...");
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP("ESP32_AULA", "********"); // Substitua pela senha do SoftAP (mín. 8 caracteres)
  WiFi.begin(ssid, senha);
  WiFi.setAutoReconnect(true);

  unsigned long inicioConexao = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - inicioConexao < 15000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    wifiEstavaConectado = true;
    registrarLog("Wi-Fi conectado com sucesso");
    registrarLog(String("SSID: ") + WiFi.SSID());
    registrarLog(String("Endereco IP: ") + WiFi.localIP().toString());
    registrarLog(String("Intensidade do sinal: ") + String(WiFi.RSSI()) + " dBm");

    // Conecta ao Broker MQTT logo após estabelecer vínculo Wi-Fi
    conectarMQTT();
  } else {
    registrarLog("Wi-Fi nao conectado. Sistema continuara tentando.");
  }

  registrarLog("Rede de emergencia ESP32_AULA ativa");
  registrarLog(String("IP ESP32_AULA: ") + WiFi.softAPIP().toString());

  // Registro das rotas HTTP e inicialização do Servidor Web
  server.on("/", paginaInicial);
  server.on("/dados", enviarDados);
  server.on("/logs", paginaLogs);
  server.on("/logdados", enviarLogs);
  server.begin();

  registrarLog("Servidor Web iniciado");
  registrarLog("Sistema iniciado");
}

// ======================================================
// LAÇO PRINCIPAL DE EXECUÇÃO (LOOP NÃO-BLOQUEANTE)
// ======================================================
void loop() {
  // 1. Atendimento de requisições HTTP e monitoramento do Wi-Fi
  server.handleClient();
  verificarWiFi();

  // 2. Manutenção da conexão MQTT e processamento de mensagens recebidas
  if (WiFi.status() == WL_CONNECTED) {
    if (!mqttClient.connected()) {
      static unsigned long ultimaTentativa = 0;
      if (millis() - ultimaTentativa > 5000) {
        ultimaTentativa = millis();
        conectarMQTT();
      }
    }
    mqttClient.poll(); // Processa callbacks de comandos vindos do Dashboard
  }

  // 3. Aquisição de dados dos sensores (LDR e PIR)
  valorLDRAtual   = analogRead(PINO_LDR);
  presencaAtual   = digitalRead(PINO_PIR);
  estaEscuroAtual = valorLDRAtual < limiteEscuro;

  // 4. Lógica de Controle da Lâmpada (Modo Automático vs. Modo Manual)
  if (!modoManual) {
    // Modo Automático: aciona somente se estiver escuro E houver presença
    if (estaEscuroAtual && presencaAtual == HIGH) {
      digitalWrite(PINO_RELE, HIGH);
      digitalWrite(PINO_LED, HIGH);
      luzLigadaAtual = true;
    } else {
      digitalWrite(PINO_RELE, LOW);
      digitalWrite(PINO_LED, LOW);
      luzLigadaAtual = false;
    }
  } else {
    // Modo Manual (Override via comando MQTT do Node-RED)
    if (estadoManualLed) {
      digitalWrite(PINO_RELE, HIGH);
      digitalWrite(PINO_LED, HIGH);
      luzLigadaAtual = true;
    } else {
      digitalWrite(PINO_RELE, LOW);
      digitalWrite(PINO_LED, LOW);
      luzLigadaAtual = false;
    }
  }

  // 5. Atualização periódica do Monitor Serial e Log Interno (a cada 500 ms)
  static unsigned long ultimoMonitor = 0;
  if (millis() - ultimoMonitor >= 500) {
    ultimoMonitor = millis();

    String mensagem = "LDR: " + String(valorLDRAtual) +
                      " | Presenca: " + String(presencaAtual) +
                      " | Ambiente: " + (estaEscuroAtual ? "ESCURO" : "CLARO") +
                      " | Luz: " + (luzLigadaAtual ? "LIGADA" : "DESLIGADA") +
                      " | Wi-Fi: ";

    if (WiFi.status() == WL_CONNECTED) {
      mensagem += "Conectado | IP: " + WiFi.localIP().toString();
    } else {
      mensagem += "Desconectado";
    }

    registrarLog(mensagem);
  }

  // 6. Publicação periódica de telemetria via MQTT (a cada 2000 ms)
  if (millis() - ultimoPublishMQTT >= 2000) {
    ultimoPublishMQTT = millis();

    if (mqttClient.connected()) {
      // Publica Luminosidade (0 a 4095)
      mqttClient.beginMessage(topicoLuminosidade);
      mqttClient.print(valorLDRAtual);
      mqttClient.endMessage();

      // Publica Presença (0 ou 1)
      mqttClient.beginMessage(topicoPresenca);
      mqttClient.print(presencaAtual);
      mqttClient.endMessage();

      // Publica Status da Iluminação ("ON" ou "OFF")
      mqttClient.beginMessage(topicoStatusLed);
      if (luzLigadaAtual) {
        mqttClient.print("ON");
      } else {
        mqttClient.print("OFF");
      }
      mqttClient.endMessage();
    }
  }
}
