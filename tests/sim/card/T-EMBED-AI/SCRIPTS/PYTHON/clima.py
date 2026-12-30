# Média e máxima das medições
import json

def ler(caminho):
    with open(caminho) as arquivo:
        return [float(linha) for linha in arquivo]

valores = ler("dados.csv")
media = sum(valores) / len(valores)
print("Média: %.1f C" % media)
print("Máxima: %.1f C" % max(valores))
