// Prueba automática: asigna y libera archivos al azar y verifica que
// (1) los bloques ocupados coinciden con el seguimiento de cada archivo y
// (2) cada acceso lógico llega al bloque físico correcto con el costo esperado.
#include "disco.hpp"
#include <cassert>
#include <iostream>
#include <map>
#include <random>
int main(){
  std::mt19937 r(1); long checks=0;
  for(int m=0;m<3;m++) for(uint32_t bkb : {1u,4u}) {
    Mecanismo mec = (Mecanismo)m;
    Disco d(4ull<<20, bkb*1024, mec);
    std::map<int,Archivo> fs; int id=1;
    for(int it=0; it<3000; it++){
      if(fs.empty() || r()%3){ Archivo a; a.id=id++; a.tamBytes=1+r()%(600*1024);
        if(d.asignar(a)==ResultadoAsignacion::Ok) fs[a.id]=a; }
      else { auto itf=std::next(fs.begin(), r()%fs.size()); d.liberar(itf->second); fs.erase(itf);}
      uint32_t occ=0; for(auto&[k,a]:fs) occ+=a.bloquesTotales(); assert(occ==d.ocupados());
      for(auto&[k,a]:fs){ uint64_t off=r()%a.tamBytes; auto res=d.acceder(a,off);
        uint32_t i=off/d.bytesDatosPorBloque(); assert(res.bloqueFisico==a.bloques[i]);
        uint32_t esp = mec==Mecanismo::Contigua?1: mec==Mecanismo::Enlazada? i+1 : i/d.entradasPorIndice()+2;
        assert(res.accesos==esp); checks++; }
    }
  }
  std::cout<<"OK "<<checks<<" verificaciones\n";
}
