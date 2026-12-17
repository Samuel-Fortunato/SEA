#!/usr/bin/env python3
"""Fonte da primeira proposta Reveal.js. Gera index.html e o guião."""
from pathlib import Path
from html import escape as E
import json, math, shutil, subprocess
D=Path(__file__).resolve().parent
dims=json.loads((D/'assets/dimensoes.json').read_text())
slides=[]
notes=[]
def slide(n,title,body,notes_text,sub='',attrs='',footer=None):
    if footer is None: footer='SEA'
    slides.append(f'<section {attrs} data-number="{n:02d}"><header class="title"><h2>{E(title)}</h2>'+ (f'<p class="sub">{E(sub)}</p>' if sub else '')+f'</header>{body}<footer class="foot"><span>{E(footer)}</span><span>{n:02d} / 18</span></footer><aside class="notes">{E(notes_text)}</aside></section>')
    notes.append((n,title,notes_text))
def content(s,cls=''):
    return '<div class="content '+cls+'">'+s+'</div>'
def photo(file,description,caption,height=320):
    return f'<figure class="photo"><div class="photo-box" style="height:{height}px" data-photo="assets/fotos/{E(file)}"><div><b>Fotografia a inserir</b><span>{E(description)}</span><code>{E(file)}</code></div></div><figcaption>{E(caption)}</figcaption></figure>'
def diag_geom(key,crop=(0,0,1,1)):
    w,h=dims[key];x0,y0,x1,y1=crop
    k=min(1176/(w*(x1-x0)),533/(h*(y1-y0)))
    return ((1176-w*k*(x1-x0))/2-w*k*x0,(533-h*k*(y1-y0))/2-h*k*y0,w*k,h*k)
def img(key,crop=(0,0,1,1),obj=None,extra=''):
    x,y,w,h=diag_geom(key,crop)
    return f'<img data-id="{obj or key}" class="{extra}" src="assets/{key}.svg" alt="{key}" style="left:{x:.3f}px;top:{y:.3f}px;width:{w:.3f}px;height:{h:.3f}px">'
def diagram(key,crop=(0,0,1,1),obj=None,over=''):
    return '<div class="diagram-window">'+img(key,crop,obj)+over+'</div>'
def curves():
    # Normalized theoretical curves from apply_curve(), a=1; not measured.
    W,H=560,390; l,t,r,b=66,22,534,340
    def pos(x,y): return l+(x+1)*(r-l)/2,b-(y+1)*(b-t)/2
    def poly(f):
        return ' '.join(f'{a:.2f},{b:.2f}' for a,b in [pos(x/100,f(x/100)) for x in range(-100,101)])
    grid=''
    for v in [-1,-.5,0,.5,1]:
        x,_=pos(v,0); _,y=pos(0,v)
        grid+=f'<path d="M{x} {t}V{b} M{l} {y}H{r}" stroke="#dce3e4" stroke-width="1"/><text x="{x}" y="{b+23}" text-anchor="middle" font-size="15" fill="#42545a">{v:g}</text><text x="{l-10}" y="{y+5}" text-anchor="end" font-size="15" fill="#42545a">{v:g}</text>'
    return f'''<svg viewBox="0 0 {W} {H}" width="100%" role="img" aria-label="Curvas teóricas linear, exponencial e sigmoide com intensidade 100%" xmlns="http://www.w3.org/2000/svg"><rect x="0" y="0" width="{W}" height="{H}" fill="white"/>{grid}<path d="M{l} {pos(0,0)[1]}H{r} M{pos(0,0)[0]} {t}V{b}" stroke="#65757b" stroke-width="1.5"/>
<polyline points="{poly(lambda x:x)}" stroke="#647981" stroke-width="3" fill="none" stroke-dasharray="7 5"/>
<polyline points="{poly(lambda x:x**3)}" stroke="#286dd3" stroke-width="4" fill="none"/>
<polyline points="{poly(lambda x:(3*x-x**3)/2)}" stroke="#087c80" stroke-width="4" fill="none"/>
<text x="{(l+r)/2}" y="385" font-size="16" text-anchor="middle" fill="#42545a">input normalizado</text><text x="15" y="{(t+b)/2}" font-size="16" text-anchor="middle" transform="rotate(-90 15 {(t+b)/2})" fill="#42545a">output normalizado</text></svg>'''
def matrix(rows):
    a='<table class="matrix"><thead><tr><th></th>'+''.join('<th>'+c+'</th>' for c in ('Roll','Pitch','Yaw','AUX','Flaps','Gear'))+'</tr></thead><tbody>'
    for i,row in enumerate(rows,1):
        a+=f'<tr><td>S{i}</td>'+''.join(f'<td class="{"zero" if not v else "flap" if j==4 else ""}">{v:+d}'+('%' if v else '')+'</td>' if v else '<td class="zero">0</td>' for j,v in enumerate(row))+'</tr>'
    return a+'</tbody></table>'
# 01
slides.append('''<section class="cover" data-number="01"><div class="course">SEA · Engenharia Aeroespacial · Universidade de Aveiro</div><h1 class="cover-title">Controlo remoto<br>com output PWM<br>configurável</h1><div class="cover-rule"></div><div class="author">Samuel e Diogo</div><div class="date">17 de dezembro de 2026</div><aside class="notes">20 s. Apresentar o projeto e a equipa.</aside></section>''')
notes.append((1,'Capa','20 s. Apresentar o projeto e a equipa.'))
# 02
slide(2,'Objetivo do projeto',content(
 '<div style="display:grid;grid-template-columns:1fr 1fr;gap:32px">'+photo('tx.jpeg','Fotografia do comando TX real, de cima ou a três quartos. Mostrar os dois joysticks, os cinco botões e o LCD ligado.','TX — comando remoto',305)+photo('rx.jpeg','Fotografia do RX real com a placa ESP32-C6, a breadboard, alimentação e os quatro servos ligados.','RX — módulo de atuação',305)+'</div><p style="font-size:27px;margin-top:27px"><strong>Medir os eixos de controlo, transmitir os valores por ESP-NOW e processá-los de forma configurável no RX, gerando quatro sinais PWM.</strong></p>'
 ),'50 s. O TX adquire os eixos dos joysticks ou a inclinação do IMU, e os estados dos botões. Transmite seis canais ao RX por ESP-NOW. O RX processa os canais segundo os parâmetros configurados e gera quatro sinais PWM.')
# 03 — formato das mensagens
slide(3,'Protocolo e failsafe',content("""
<div class="packet">
  <div>Versão<br><strong>1 B</strong></div>
  <div>Tipo<br><strong>1 B</strong></div>
  <div>Sequência<br><strong>2 B</strong></div>
  <div>Sessão<br><strong>4 B</strong></div>
  <div class="payload">Payload<br><strong>0–88 B</strong></div>
</div>
<p class="small muted" style="margin:9px 0 23px">Cabeçalho de 8 bytes + dados específicos de cada tipo de mensagem</p>
<div class="cols" style="grid-template-columns:1.28fr .72fr;gap:46px">
  <div>
    <table>
      <thead><tr><th>ID</th><th>Tipo</th><th>Payload</th><th class="num">Total</th></tr></thead>
      <tbody>
        <tr><td>1</td><td>CONTROL</td><td>6 × int16</td><td class="num">20 B</td></tr>
        <tr><td>2</td><td>GET</td><td>—</td><td class="num">8 B</td></tr>
        <tr><td>3</td><td>RESPONSE</td><td>Configuração</td><td class="num">96 B</td></tr>
        <tr><td>4</td><td>SET</td><td>Configuração</td><td class="num">96 B</td></tr>
        <tr><td>5</td><td>ACK</td><td>Resultado</td><td class="num">9 B</td></tr>
      </tbody>
    </table>
  </div>
  <div class="failsafe">
    <h3>Failsafe</h3>
    <p class="big-number">200 ms</p>
    <p>Sem receber um novo CONTROL válido, o RX coloca os servos nos centros configurados.</p>
    <p class="small muted" style="margin-top:20px">O número de sequência permite rejeitar mensagens repetidas ou antigas.</p>
  </div>
</div>
"""),'50 s. Cada mensagem tem um cabeçalho fixo e um payload dependente do tipo. CONTROL transporta seis inteiros de 16 bits. GET consulta; RESPONSE devolve; SET altera; ACK indica o resultado. O RX centra os servos após 200 ms sem novo CONTROL válido.')
# 04 — sequência de comunicação
slide(4,'Comunicação ESP-NOW',content("""
<div class="communication">
  <div class="communication-text">
    <h3>Ligação direta entre os ESP32</h3>
    <p>Sem router nem configuração IP.</p>
    <div class="rule"></div>
    <h3>Controlo periódico</h3>
    <p>50 Hz — um envio a cada 20 ms.</p>
    <div class="rule"></div>
    <h3>Configuração remota</h3>
    <p>Pedido e resposta com o mesmo número de sequência. Até 3 tentativas, timeout de 250 ms.</p>
    <p class="small muted" style="margin-top:15px">Sequência ilustrativa, não à escala temporal.</p>
  </div>
  <div class="sequence-panel">
    <svg viewBox="0 0 725 465" width="100%" role="img" aria-label="Sequência exemplificativa de mensagens CONTROL, GET, RESPONSE, SET e ACK">
      <defs>
        <marker id="seq-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M0 0L10 5L0 10Z" fill="#286dd3"/></marker>
        <marker id="cfg-arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M0 0L10 5L0 10Z" fill="#087c80"/></marker>
      </defs>
      <g font-family="Arial" font-size="21" fill="#182b36" text-anchor="middle" font-weight="bold">
        <text x="100" y="29">TX</text><text x="625" y="29">RX</text>
      </g>
      <g stroke="#87999e" stroke-width="2" stroke-dasharray="5 6"><path d="M100 42V455 M625 42V455"/></g>
      <g stroke="#286dd3" stroke-width="2.5" marker-end="url(#seq-arrow)">
        <path d="M100 78H625"/><path d="M100 125H625"/><path d="M100 267H625"/><path d="M100 439H625"/>
      </g>
      <g stroke="#087c80" stroke-width="2.5" marker-end="url(#cfg-arrow)">
        <path d="M100 172H625"/><path d="M625 219H100"/><path d="M100 344H625"/><path d="M625 391H100"/>
      </g>
      <g text-anchor="middle" font-family="Arial" font-size="19" fill="#286dd3">
        <text x="362" y="68">CONTROL (1) · seq. n</text><text x="362" y="115">CONTROL (1) · seq. n+1</text>
        <text x="362" y="257">CONTROL (1) · seq. n+2</text><text x="362" y="429">CONTROL (1) · seq. …</text>
      </g>
      <g text-anchor="middle" font-family="Arial" font-size="19" fill="#087c80">
        <text x="362" y="162">GET (2) · seq. k</text><text x="362" y="209">RESPONSE (3) · seq. k</text>
        <text x="362" y="334">SET (4) · seq. k+1</text><text x="362" y="381">ACK (5) · seq. k+1</text>
      </g>
      <text x="362" y="302" text-anchor="middle" font-family="Arial" font-size="16" fill="#56636b">… edição dos parâmetros no TX …</text>
    </svg>
  </div>
</div>
"""),'50 s. ESP-NOW permite comunicação direta entre os dois ESP32. Mostrar CONTROL a cada 20 ms, depois GET/RESPONSE e SET/ACK. O controlo continua durante a configuração. CONTROL e configuração têm contadores de sequência independentes. As respostas repetem a sequência do pedido. O exemplo não representa tempos medidos.')
# 05
slide(5,'Proposta inicial',diagram('funcional-inicial'), '40 s. Mostrar o projeto originalmente pensado, de 3 de dezembro: IMU e retorno opcional, foco numa mistura de flaperons e persistência RX. Não explicar em detalhe uma versão antiga.',footer='3 de dezembro de 2026')
# 06
x,y,w,h=diag_geom('funcional-atual')
highlight=f'''<div class="diagram-overlay fragment fade-out" style="left:{x}px;top:{y}px;width:{w}px;height:{h}px"><svg viewBox="0 0 1000 429" xmlns="http://www.w3.org/2000/svg"><g fill="none" stroke="#b65c21" stroke-width="2.8" stroke-dasharray="7 4"><rect x="180" y="113" width="110" height="60"/><rect x="342" y="113" width="122" height="60"/><rect x="172" y="276" width="125" height="62"/><rect x="460" y="214" width="81" height="42"/><rect x="675" y="190" width="124" height="62"/><rect x="844" y="275" width="121" height="58"/></g></svg></div>'''
slide(6,'Arquitetura implementada',diagram('funcional-atual',over=highlight),'1 min. Comparar nas mesmas posições: IMU integrado, NVS TX, botões com funções contextuais, retorno obrigatório para configuração, mixing geral e quatro saídas configuráveis. Avançar uma vez para retirar os destaques. Não sugerir que os blocos tracejados são hardware novo: são alterações de requisitos/implementação.',footer='IMU · NVS no TX · botões contextuais · retorno · mixing 4 × 6 · servos configuráveis')
# 07–10
def task(n,title,crop,footer,note):
    slide(n,title,diagram('tasks-base',crop,'task-diagram'),note,attrs='data-auto-animate data-auto-animate-id="tasks" data-auto-animate-duration="0.85"',footer=footer)
slide(7, 'Esquema elétrico', content("""
<div class="cols" style="gap:26px">
  <figure class="photo">
    <h3 style="margin-bottom:10px">TX — Comando remoto</h3>
    <div style="height:405px;display:flex;align-items:center;justify-content:center">
      <img src="assets/fotos/esquematico-tx.jpeg" alt="Esquema elétrico TX" style="max-width:100%;max-height:405px;object-fit:contain">
    </div>
    <figcaption>ADC · GPIO · I²C</figcaption>
  </figure>
  <figure class="photo">
    <h3 style="margin-bottom:10px">RX — Módulo de atuação</h3>
    <div style="height:405px;display:flex;align-items:center;justify-content:center">
      <img src="assets/fotos/esquematico-rx.jpeg" alt="Esquema elétrico RX" style="max-width:100%;max-height:405px;object-fit:contain">
    </div>
    <figcaption>Quatro sinais PWM · alimentação dos servos a 5 V</figcaption>
  </figure>
</div>
"""), '30 s. Destacar os quatro eixos ADC, os cinco botões, o bus I²C partilhado pelo LCD e IMU e os quatro GPIO de PWM do RX. Referir a alimentação dos servos a 5 V e a massa comum. Os pull-ups externos desenhados representam a proposta; na montagem de bancada foram ativados os pull-ups internos.', footer='Ligações físicas dos dois módulos')
task(8,'Arquitetura de tasks',(0,0,1,1),'FreeRTOS · tick de 1 kHz','30 s. Cada módulo tem tarefas e recursos independentes. Neste estado estão ocultos os elementos de diagnóstico para facilitar a leitura. Explicar a legenda e avançar para o TX.')
task(9,'TX — aquisição, interface e transmissão',(0,.24,.59,.85),'Amostragem 100 Hz · interface até 10 Hz · CONTROL a 50 Hz','1 min 45 s. Seguir os dados da esquerda para a direita: joysticks e IMU a 100 Hz, filas de um elemento para a amostra recente. Botões por interrupção e debounce. LCD e IMU partilham I²C. Interface edita parâmetros, estado TX protegido por mutex. Task transmissão escolhe a fonte, envia CONTROL a 50 Hz e gere GET/SET e respostas. Prioridade da transmissão 6, aquisição 5, botões 4, interface 3.')
task(10,'RX — receção e atuação',(.60,.38,1,.80),'Callback Wi-Fi → queue RX [16] → task atuação → LEDC','1 min. Callback só copia para a fila sem bloquear. Task atuação de prioridade 5 descodifica, valida, calcula PWM e processa configuração. LEDC gera quatro sinais de 50 Hz em hardware. Configuração RX ativa e NVS. Failsafe por timeout.')
# 10 — calibração, normalização e curvas
slide(11,'Processamento dos sinais',content("""
<div class="signal-grid">
  <div>
    <h3>Calibração e normalização (TX)</h3>
    <p class="small" style="margin:10px 0 12px">Após uma média móvel de 20 amostras, usar o mínimo, o centro e o máximo medidos na calibração. A zona morta à volta do centro evita pequenos movimentos involuntários.</p>
    <svg viewBox="0 0 555 181" width="100%" role="img" aria-label="Valores ADC calibrados mapeados para o intervalo simétrico de 16 bits">
      <rect x="0" y="0" width="555" height="181" fill="#fff"/>
      <g font-family="Arial" font-size="17" fill="#42545a" text-anchor="middle">
        <text x="49" y="25">mínimo</text><text x="275" y="25">centro</text><text x="506" y="25">máximo</text>
        <text x="49" y="155">−32767</text><text x="275" y="155">0</text><text x="506" y="155">+32767</text>
      </g>
      <rect x="252" y="40" width="46" height="29" fill="#d9eae8"/>
      <path d="M49 55H506 M49 40V69 M275 40V69 M506 40V69" stroke="#647981" stroke-width="2"/>
      <g stroke="#087c80" stroke-width="2.5" fill="none"><path d="M49 77V126 M275 77V126 M506 77V126"/><path d="M43 120L49 126L55 120 M269 120L275 126L281 120 M500 120L506 126L512 120"/></g>
      <text x="275" y="94" text-anchor="middle" font-size="14" font-family="Arial" fill="#087c80" transform="translate(0,-10)">zona morta</text>
    </svg>
    <p class="small"><strong>int16_t:</strong> 16 bits com sinal; 2¹⁵ − 1 = 32767. Usa-se −32767 a +32767 para manter a simetria.</p>
    <p class="small muted" style="margin-top:10px">IMU: subtrair o ângulo neutro e mapear a inclinação máxima configurada para os mesmos extremos.</p>
  </div>
  <div>
    <h3>Curvas de resposta (RX)</h3>
    <div class="curve-chart">"""+curves()+"""</div>
    <div class="curve-formulas">
      <span class="muted">Linear: y = x</span>
      <span style="color:var(--blue)">Expo: y = (1−a)x + ax³</span>
      <span class="accent">S: y = (1−a)x + a(3x−x³)/2</span>
    </div>
    <p class="small muted" style="margin-top:9px">x ∈ [−1, 1] · a = intensidade / 100<br>Gráfico teórico: intensidade de 100%.</p>
  </div>
</div>
"""),'1 min. Média móvel de 20 amostras. Calibração mede os limites e a posição neutra reais de cada eixo; a normalização mapeia cada lado da zona morta para o intervalo simétrico de int16_t. 32767 é o máximo positivo de 16 bits com sinal, 2^15−1, e usamos −32767 para ter simetria. No IMU a referência é o ângulo neutro e o curso angular configurado. No RX a curva ajusta a resposta de cada canal; intensidade interpola entre linear e a curva selecionada. Flaps OFF passa a zero antes das curvas.')
# 12
flaps=[[100,0,0,0,30,0],[-100,0,0,0,30,0],[0,100,0,0,0,0],[0,0,100,0,0,0]]
elevons=[[50,50,0,0,0,0],[-50,50,0,0,0,0],[0,0,0,100,0,0],[0,0,100,0,0,0]]
slide(12,'Mixing e limites de atuação',content('''
<div class="flow" style="margin-bottom:23px"><div class="stage">6 canais<br>após curvas</div><span class="arrow">→</span><div class="stage"><strong>Matriz 4 × 6</strong><br>soma ponderada</div><span class="arrow">→</span><div class="stage">Saturação<br>−100…+100%</div><span class="arrow">→</span><div class="stage">Inversão<br>por servo</div><span class="arrow">→</span><div class="stage">4 pulsos PWM<br>min / centro / max</div></div>
<div class="cols" style="gap:34px"><div><h3 style="margin-bottom:9px">Flaperons</h3>'''+matrix(flaps)+'''</div><div><h3 style="margin-bottom:9px">Elevons</h3>'''+matrix(elevons)+'''</div></div>
<div class="result-line" style="display:flex;gap:30px;align-items:center"><div class="formula" style="font-size:28px">100% + 30% = 130% → 100%</div><div class="small">Roll máximo + Flaps ON: saturação garante o limite configurado. Flaps OFF não introduz offset.</div></div>
<p class="small muted" style="margin-top:14px">Outros presets: One to one · Sum / cancel · Flaps / Gear. Edição manual de todos os coeficientes.</p>
'''),'1 min 10 s. Os coeficientes em firmware usam escala 1000. Mostrar diferença entre flaperons (Roll diferencial, Flaps conjunto) e elevons (Roll diferencial, Pitch conjunto). S1 e S2 asas, S4 leme, S3 profundor/AUX. Saturar após a soma e antes da inversão; converter separadamente cada metade do intervalo PWM. Exemplo: +100% Roll e +30% Flaps saturam a saída S1. Os pulsos por defeito são 500/1500/2500 µs, configuráveis.')
# 13
slide(13,'Interface e configuração remota',content('''
<div style="display:grid;grid-template-columns:475px 1fr;gap:40px"><div>'''+photo('lcd.jpeg','Fotografia de perto do LCD ligado, de preferência no menu RX settings ou Mixing presets; mostrar as legendas dos cinco botões.','LCD 20 × 4 · cinco botões',290)+'''</div><div><h3>TX settings</h3><p style="font-size:22px;margin-top:8px">Modo de controlo, calibração, dead zones, inversão dos eixos e neutro IMU.</p><div class="rule" style="margin:15px 0"></div><h3>RX settings</h3><p style="font-size:22px;margin-top:8px">Presets, mixing manual, curvas, limites, centro e inversão dos servos.</p><div class="rule" style="margin:15px 0"></div><h3>Persistência</h3><p style="font-size:22px;margin-top:8px">Cada módulo guarda os seus parâmetros em NVS.</p></div></div>
<div class="flow" style="margin-top:24px"><div class="stage">GET<br>ler configuração</div><span class="arrow">→</span><div class="stage">Editar no TX<br>cópia em RAM</div><span class="arrow">→</span><div class="stage">SET<br>confirmar alterações</div><span class="arrow">→</span><div class="stage">RX valida<br>e persiste</div><span class="arrow">→</span><div class="stage">ACK</div></div>
'''),'1 min 15 s. O LCD tem modo de controlo e menus. Botões mudam de função entre controlo e navegação. O TX consulta o RX (fonte de verdade), edita uma cópia e envia SET quando se confirma Save & exit. O RX só confirma sucesso depois da persistência. Se o ACK se perder, repetir/consultar. Failsafe independente da configuração.')
# 14
diag_attrs = 'data-auto-animate data-auto-animate-id="diagnostics" data-auto-animate-duration="0.85"'
diag_full = diagram('tasks-base', obj='diag-base',
                    over=img('tasks-completo', obj='diag-full', extra='fragment fade-in diagram-replacement'))
slide(14, 'Diagnóstico', diag_full,
      '15 s. Mostrar a visão geral e avançar para revelar as tasks e ligações de diagnóstico. Os dados são publicados pelos produtores, sem consumir as queues de controlo.',
      attrs=diag_attrs, footer='Monitorização independente do percurso de controlo')
slide(15, 'Diagnóstico — TX',
      diagram('tasks-completo', (.32, .04, .62, .31), 'diag-full'),
      '15 s. As tasks do TX publicam snapshots e contadores no estado partilhado. A task de diagnóstico, de prioridade 1, lê esse estado e atualiza o dashboard a cada 300 ms.',
      attrs=diag_attrs, footer='TX · snapshots e contadores → diagnóstico → ESP Monitor')
slide(16, 'Diagnóstico — RX',
      diagram('tasks-completo', (.69, .04, .95, .38), 'diag-full'),
      '15 s. O callback e a task de atuação publicam contadores, estado da ligação e PWM. A task de diagnóstico consulta os dados e imprime-os a cada segundo.',
      attrs=diag_attrs, footer='RX · estado da ligação e PWM → diagnóstico → ESP Monitor')
slide(17, 'Diagnóstico — terminais', content(
      '<div class="cols" style="gap:28px">'+photo('diagnostico-tx.jpeg','Captura real do esp-monitor do TX: gráficos dos joysticks e IMU, estado da ligação, componentes e recent logs.','TX · atualização a 300 ms',385)+photo('diagnostico-rx.jpeg','Captura real do esp-monitor do RX: estado da ligação, quatro pulsos PWM, RSSI e contadores.','RX · atualização a 1 s',385)+'</div><p class="small muted" style="margin-top:22px">Snapshots e contadores; as tasks de diagnóstico não retiram comandos das queues.</p>'),
      '10 s. Mostrar os dois terminais; passar rapidamente caso as capturas ainda não estejam disponíveis.',
      footer='Monitorização independente do percurso de controlo')
# 17 — conclusão
slide(18,'Conclusão',content("""
<div class="conclusion-grid">
  <div class="results">
    <h3>Resultados</h3>
    <div class="rule"></div>
    <div class="metric">
      <strong>24/24</strong>
      <p>Construção e validação das mensagens</p>
    </div>
    <div class="metric">
      <strong>25/25</strong>
      <p>Curvas, mixing, PWM e failsafe</p>
    </div>
    <p class="small muted">Integração TX–RX, reconexão, persistência e controlo por joysticks e IMU.</p>
  </div>
  <div class="improvements">
    <h3>Trabalho futuro</h3>
    <div class="rule"></div>
    <ul>
      <li><strong>Protocolo v2:</strong> rever o cabeçalho, incluindo os 4 bytes de sessão.</li>
      <li><strong>Tratamento de erros:</strong> recuperação ativa de falhas I²C, filas cheias e timeouts.</li>
      <li><strong>FreeRTOS:</strong> medir a utilização máxima de stacks e queues e redimensioná-las.</li>
      <li><strong>IMU:</strong> combinar acelerómetro e giroscópio.</li>
      <li><strong>Desempenho:</strong> medir latência e otimizar consumo.</li>
      <li><strong>Demonstração:</strong> maquete com superfícies móveis ou avião RC.</li>
    </ul>
  </div>
</div>
<div class="closing">
  <p>Dois ESP32: aquisição e transmissão de comandos, processamento configurável e geração de quatro sinais PWM.</p>
  <h2>Obrigado.</h2>
</div>
"""),'1 min 15 s. Referir os resultados dos testes do protocolo e da atuação (25/25 no ensaio de 15/12), bem como a integração. Melhorias: rever o tamanho do identificador de sessão sem perder a deteção de reinícios do TX; reagir a falhas de I²C, perdas de eventos e timeouts em vez de apenas contabilizá-los; medir o stack high-water mark e a ocupação máxima das filas antes de reduzir as capacidades atuais, incluindo as filas de botões e RX de 16 elementos. Combinar acelerómetro e giroscópio, medir latência e consumo. Numa fase futura, integrar uma maquete ou um avião RC após a validação de segurança necessária. Retomar o objetivo e agradecer.')
assert len(slides)==18
head='''<!doctype html>
<html lang="pt-PT"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>SEA — Controlo remoto PWM configurável</title><link rel="stylesheet" href="vendor/reset.css"><link rel="stylesheet" href="vendor/reveal.css"><link rel="stylesheet" href="estilo.css"></head><body><div class="reveal"><div class="slides">
'''
end='''</div></div><script src="vendor/reveal.js"></script><script src="apresentacao.js"></script></body></html>'''
(D/'index.html').write_text(head+'\n'.join(slides)+'\n'+end)
(D/'guiao.md').write_text('# Guião de apresentação — 15 minutos\n\nCerca de 14 minutos de apresentação; margem de cerca de 1 minuto. Texto de apoio, não para ler.\n\n'+'\n\n'.join(f'## {n:02d}. {title}\n\n{note}' for n,title,note in notes)+'\n')
if formatter := shutil.which('prettier'):
    subprocess.run([formatter, '--write', '--print-width', '100', '--tab-width', '2', str(D/'index.html')], check=True)
print(f'{len(slides)} slides gerados')
