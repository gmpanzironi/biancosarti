# SPDX-License-Identifier: MPL-2.0
# pcm.h: BIANCOSARTI's Rhodes alone, out of its own pcm.h (argument 1)
import re,sys,os
s=open(sys.argv[1]).read()
n=20; regs=s[s.index('PCM_REG[] = {\n')+14:].split('\n')
end=int(re.match(r'\{(\d+)',regs[n])[1]); d=re.split(r'uint8_t PCM\[[^]]*\] = \{',s)[1].split('}')[0].replace('\n','').split(',')[:end]
co=re.search(r'static const float PCM_CO.*?;\n',s)[0]; ty=re.search(r'typedef struct \{.*?pcm_reg_t;\n',s)[0]
open(os.path.join(os.path.dirname(__file__),'..','pcm.h'),'w').write('/* made by samples/trim.py from BIANCOSARTI\'s: a Rhodes by Jeff Learman, see samples/CREDITS.md */\n#pragma once\n#include <stdint.h>\n'+ty+co+f'#define PCM_N {n}u\nstatic const pcm_reg_t PCM_REG[PCM_N] = {{\n'+'\n'.join(regs[:n])+'\n};\nstatic const uint8_t PCM[] = {\n'+'\n'.join(','.join(d[i:i+60])+',' for i in range(0,len(d),60))+'\n};\n');print(len(d))
