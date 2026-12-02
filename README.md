# 💡 Smart Light IoT — Controle Inteligente de Iluminação com ESP32 & MQTT

![C++](https://img.shields.io/badge/C%2B%2B-00599C?style=for-the-badge&logo=c%2B%2B&logoColor=white)
![ESP32](https://img.shields.io/badge/ESP32-E7352C?style=for-the-badge&logo=espressif&logoColor=white)
![MQTT](https://img.shields.io/badge/MQTT-660066?style=for-the-badge&logo=eclipse-mosquitto&logoColor=white)
![IoT](https://img.shields.io/badge/IoT-Node--RED_Dashboard-8F0000?style=for-the-badge&logo=nodered&logoColor=white)

Firmware embarcado em **C++ para microcontrolador ESP32** voltado à automação inteligente de iluminação e eficiência energética, integrando sensores de luminosidade (**LDR**) e presença (**PIR HC-SR501**), acionamento de carga por **Módulo Relé**, **Servidor Web HTTP embarcado** com logs em tempo real e telemetria bidirecional via **MQTT + Node-RED Dashboard 2.0**.

---

## ✨ Principais Recursos Implementados

- **🤖 Operação Híbrida (Automático & Manual Remoto):**
  - **Modo Automático:** aciona a carga apenas quando há ambiente escuro (`ADC < 1800`) **e** detecção simultânea de presença humana via sensor PIR.
  - **Modo Manual (Override via MQTT):** comandos remotos `"ON"`, `"OFF"` ou retorno para `"AUTO"` a partir do Dashboard Node-RED.
- **📡 Conectividade Wi-Fi Resiliente (`WIFI_AP_STA`):**
  - Conexão simultânea à rede Wi-Fi local com rotina de reconexão **não-bloqueante via `millis()`** e Ponto de Acesso próprio de contingência (*SoftAP* embarcado) para acesso local mesmo sem roteador.
- **🌐 Servidor Web Embarcado (HTTP Porta 80):**
  - Dashboard embarcado com atualização assíncrona via API JSON a cada `500 ms` (`/` e `/dados`).
  - **Terminal de Logs em Tempo Real (`/logs` e `/logdados`):** buffer circular de `8.000` caracteres em RAM para diagnóstico remoto sem cabo serial.
- **📊 Telemetria e Controle via Protocolo MQTT:**
  - Publicação periódica a cada `2 s` de luminosidade, detecção de presença e estado do relé/LED, com assinatura assíncrona de tópico de comandos.

---

## 🏗️ Arquitetura IoT

```mermaid
flowchart LR
    LDR["☀️ Sensor LDR (GPIO 34 / ADC)"] --> ESP["⚡ ESP32 (Firmware C++)"]
    PIR["🚶 Sensor PIR HC-SR501 (GPIO 27)"] --> ESP
    ESP --> RELE["🔌 Módulo Relé (GPIO 26) + LED Status (GPIO 25)"]
    ESP <-->|"Telemetria & Override (MQTT 1883)"| BROKER["☁️ Broker MQTT"]
    BROKER <--> NR["📊 Node-RED Dashboard 2.0"]
    ESP <-->|"API JSON (/dados) & Logs (/logs)"| WEB["🌐 WebServer HTTP Embarcado (Porta 80)"]
```

---

## 🔌 Mapeamento de Pinos (Hardware ESP32)

| Componente | Pino ESP32 | Tipo | Função |
| :--- | :--- | :--- | :--- |
| **Sensor de Luminosidade (LDR)** | `GPIO 34` | Entrada Analógica (`ADC1_CH6`) | Medição de luminosidade ambiente |
| **Sensor de Presença (PIR HC-SR501)** | `GPIO 27` | Entrada Digital | Detecção de movimento/presença |
| **Módulo Relé Eletromecânico** | `GPIO 26` | Saída Digital | Acionamento da carga de iluminação |
| **LED Indicador de Status** | `GPIO 25` | Saída Digital | Sinalização visual sincronizada ao relé |

---

## 🚀 Como Compilar e Carregar no ESP32

### Pré-requisitos
- **Arduino IDE** ou **PlatformIO** com suporte à placa **ESP32 (Espressif)**
- Biblioteca **`ArduinoMqttClient`** instalada no Gerenciador de Bibliotecas

### Configuração
1. Clone o repositório:
   ```bash
   git clone https://github.com/DaviMirandaVaz/Smart-Light-ESP32-IoT.git
   ```
2. Abra `smart_light_esp32/smart_light_esp32.ino` na Arduino IDE.
3. Configure suas credenciais locais de rede Wi-Fi e Broker MQTT nas constantes `ssid`, `senha`, `broker`, `mqttUsuario` e `mqttSenha`.
4. Selecione a placa **ESP32 Dev Module** e faça o upload do firmware.

---

## 👨‍💻 Autor

Desenvolvido por **Davi Miranda Vaz** *(em equipe na disciplina de Tópicos Especiais — IFSULDEMINAS)*  
🎓 Ciência da Computação — IFSULDEMINAS | Técnico em Eletrotécnica  
🔗 [LinkedIn](https://www.linkedin.com/in/davimirandavaz/) • [GitHub](https://github.com/DaviMirandaVaz)
