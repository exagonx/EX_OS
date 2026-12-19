#include <vector>
namespace geo {
class Forma {
public:
    virtual double area() const = 0;
    int lati;
private:
    double *punti;
};
}
template <typename T>
T massimo(T a, T b) { return a > b ? a : b; }

double geo::Forma::perimetro(int scala) {
    std::vector<int> v;
    auto conto = v.size();
    return conto * scala;
}
using Numero = long long;
