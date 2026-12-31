# functions.toml -> functions-ok.toml: the functions codegen could not translate are marked, codegen then leaves them out
bad={l.split()[0] for l in open('stubs.txt')}; t=open('functions.toml').read()
for b in bad:
    a=f'addr = {b}\nkind = "function"'; assert t.count(a)==1,b; t=t.replace(a,f'addr = {b}\nkind = "untranslated"')
open('functions-ok.toml','w').write(t)
