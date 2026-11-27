#include <metashift/metashift.hpp>

class Account {
public:
    int id = 0;

private:
    double balance = 0;
};

int main() { return metashift::to_value(Account{}).is_object() ? 0 : 1; }
