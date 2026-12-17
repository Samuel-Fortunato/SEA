#!/usr/bin/env python3
"""Regenera os SVG da apresentação, sem alterar os diagramas originais."""
from pathlib import Path
import shutil, subprocess as sp, tempfile, glob, re, json
here=Path(__file__).resolve().parent
repo=here.parent
assets=here/'assets'
def command(name):
    exe=shutil.which(name)
    if exe: return exe
    found=glob.glob('/nix/store/*-poppler-utils-*/bin/'+name)
    if found: return sorted(found)[-1]
    raise SystemExit('Instalar poppler-utils: '+name)
cairo=command('pdftocairo'); info=command('pdfinfo')
def convert(pdf,name):
    sp.run([cairo,'-svg',str(pdf),str(assets/(name+'.svg'))],check=True)
    s=sp.check_output([info,str(pdf)],text=True)
    return list(map(float,re.search(r'Page size:\s+([\d.]+) x ([\d.]+) pts',s).groups()))
sizes={}
for name,source in [('funcional-inicial','diagrama-funcional/diagrama-funcional.pdf'),('funcional-atual','diagrama-funcional/diagrama-funcional-atual.pdf')]:
    sizes[name]=convert(repo/source,name)
# Render the same source twice; invisible scopes preserve geometry in the first version.
with tempfile.TemporaryDirectory() as tmp:
    t=Path(tmp); src=repo/'diagrama-tasks/diagrama-tasks.tex'
    original=src.read_text()
    shutil.copy(src.parent/'estilos-tikz.tex',t)
    full=original
    base=full
    for start,end in [('% Diagnóstico: ligações reais','% Envolventes do firmware.'),('% Publicação de diagnóstico:','% Aquisição e botões.'),('% Consulta de diagnóstico e output série.','% Legenda.'),('\\draw[diagflow] (14.0,-10.0)','\\node[note] at (-6.2,-11.6)')]:
        a=base.index(start); b=base.index(end,a)
        base=base[:a]+'\\begin{scope}[opacity=0]\n'+base[a:b]+'\\end{scope}\n'+base[b:]
    for name,tex in [('tasks-base',base),('tasks-completo',full)]:
        (t/(name+'.tex')).write_text(tex)
        result=sp.run(['pdflatex','-halt-on-error','-interaction=nonstopmode',name+'.tex'],cwd=t,capture_output=True,text=True)
        if result.returncode: raise SystemExit(result.stdout[-3500:])
        sizes[name]=convert(t/(name+'.pdf'),name)
    assert sizes['tasks-base']==sizes['tasks-completo'],sizes
(assets/'dimensoes.json').write_text(json.dumps(sizes,indent=2))
print(sizes)
