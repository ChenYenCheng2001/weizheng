import json,sys
u=float(open(sys.argv[1][1:]).read())
d=[{"i":i,"s":str(i)*8} for i in range(int(60000*u))]
print(len(json.dumps(d)))
