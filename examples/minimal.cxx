#include <iostream>

#include <pqxx/pqxx>


// Absolutely minimal test application: query the database for a string, get
// the result, and print it.  Doesn't even need a table.
int main()
{
  // Connect to the database with default parameters.
  pqxx::connection cx;
  // Start a transaction on that connection.
  pqxx::transaction tx{cx};
  // Query something.
  std::cout << tx.query_value<std::string>("SELECT 'Hello world'") << '\n';
}
