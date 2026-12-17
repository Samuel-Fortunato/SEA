# Guião de apresentação — 15 minutos

Cerca de 14 minutos de apresentação; margem de cerca de 1 minuto. Texto de apoio, não para ler.

## 01. Capa

20 s. Apresentar o projeto e a equipa.

## 02. Objetivo do projeto

50 s. O TX adquire os eixos dos joysticks ou a inclinação do IMU, e os estados dos botões. Transmite seis canais ao RX por ESP-NOW. O RX processa os canais segundo os parâmetros configurados e gera quatro sinais PWM.

## 03. Protocolo e failsafe

50 s. Cada mensagem tem um cabeçalho fixo e um payload dependente do tipo. CONTROL transporta seis inteiros de 16 bits. GET consulta; RESPONSE devolve; SET altera; ACK indica o resultado. O RX centra os servos após 200 ms sem novo CONTROL válido.

## 04. Comunicação ESP-NOW

50 s. ESP-NOW permite comunicação direta entre os dois ESP32. Mostrar CONTROL a cada 20 ms, depois GET/RESPONSE e SET/ACK. O controlo continua durante a configuração. CONTROL e configuração têm contadores de sequência independentes. As respostas repetem a sequência do pedido. O exemplo não representa tempos medidos.

## 05. Proposta inicial

40 s. Mostrar o projeto originalmente pensado, de 3 de dezembro: IMU e retorno opcional, foco numa mistura de flaperons e persistência RX. Não explicar em detalhe uma versão antiga.

## 06. Arquitetura implementada

1 min. Comparar nas mesmas posições: IMU integrado, NVS TX, botões com funções contextuais, retorno obrigatório para configuração, mixing geral e quatro saídas configuráveis. Avançar uma vez para retirar os destaques. Não sugerir que os blocos tracejados são hardware novo: são alterações de requisitos/implementação.

## 07. Esquema elétrico

30 s. Destacar os quatro eixos ADC, os cinco botões, o bus I²C partilhado pelo LCD e IMU e os quatro GPIO de PWM do RX. Referir a alimentação dos servos a 5 V e a massa comum. Os pull-ups externos desenhados representam a proposta; na montagem de bancada foram ativados os pull-ups internos.

## 08. Arquitetura de tasks

30 s. Cada módulo tem tarefas e recursos independentes. Neste estado estão ocultos os elementos de diagnóstico para facilitar a leitura. Explicar a legenda e avançar para o TX.

## 09. TX — aquisição, interface e transmissão

1 min 45 s. Seguir os dados da esquerda para a direita: joysticks e IMU a 100 Hz, filas de um elemento para a amostra recente. Botões por interrupção e debounce. LCD e IMU partilham I²C. Interface edita parâmetros, estado TX protegido por mutex. Task transmissão escolhe a fonte, envia CONTROL a 50 Hz e gere GET/SET e respostas. Prioridade da transmissão 6, aquisição 5, botões 4, interface 3.

## 10. RX — receção e atuação

1 min. Callback só copia para a fila sem bloquear. Task atuação de prioridade 5 descodifica, valida, calcula PWM e processa configuração. LEDC gera quatro sinais de 50 Hz em hardware. Configuração RX ativa e NVS. Failsafe por timeout.

## 11. Processamento dos sinais

1 min. Média móvel de 20 amostras. Calibração mede os limites e a posição neutra reais de cada eixo; a normalização mapeia cada lado da zona morta para o intervalo simétrico de int16_t. 32767 é o máximo positivo de 16 bits com sinal, 2^15−1, e usamos −32767 para ter simetria. No IMU a referência é o ângulo neutro e o curso angular configurado. No RX a curva ajusta a resposta de cada canal; intensidade interpola entre linear e a curva selecionada. Flaps OFF passa a zero antes das curvas.

## 12. Mixing e limites de atuação

1 min 10 s. Os coeficientes em firmware usam escala 1000. Mostrar diferença entre flaperons (Roll diferencial, Flaps conjunto) e elevons (Roll diferencial, Pitch conjunto). S1 e S2 asas, S4 leme, S3 profundor/AUX. Saturar após a soma e antes da inversão; converter separadamente cada metade do intervalo PWM. Exemplo: +100% Roll e +30% Flaps saturam a saída S1. Os pulsos por defeito são 500/1500/2500 µs, configuráveis.

## 13. Interface e configuração remota

1 min 15 s. O LCD tem modo de controlo e menus. Botões mudam de função entre controlo e navegação. O TX consulta o RX (fonte de verdade), edita uma cópia e envia SET quando se confirma Save & exit. O RX só confirma sucesso depois da persistência. Se o ACK se perder, repetir/consultar. Failsafe independente da configuração.

## 14. Diagnóstico

15 s. Mostrar a visão geral e avançar para revelar as tasks e ligações de diagnóstico. Os dados são publicados pelos produtores, sem consumir as queues de controlo.

## 15. Diagnóstico — TX

15 s. As tasks do TX publicam snapshots e contadores no estado partilhado. A task de diagnóstico, de prioridade 1, lê esse estado e atualiza o dashboard a cada 300 ms.

## 16. Diagnóstico — RX

15 s. O callback e a task de atuação publicam contadores, estado da ligação e PWM. A task de diagnóstico consulta os dados e imprime-os a cada segundo.

## 17. Diagnóstico — terminais

10 s. Mostrar os dois terminais; passar rapidamente caso as capturas ainda não estejam disponíveis.

## 18. Conclusão

1 min 15 s. Referir os resultados dos testes do protocolo e da atuação (25/25 no ensaio de 15/12), bem como a integração. Melhorias: rever o tamanho do identificador de sessão sem perder a deteção de reinícios do TX; reagir a falhas de I²C, perdas de eventos e timeouts em vez de apenas contabilizá-los; medir o stack high-water mark e a ocupação máxima das filas antes de reduzir as capacidades atuais, incluindo as filas de botões e RX de 16 elementos. Combinar acelerómetro e giroscópio, medir latência e consumo. Numa fase futura, integrar uma maquete ou um avião RC após a validação de segurança necessária. Retomar o objetivo e agradecer.
