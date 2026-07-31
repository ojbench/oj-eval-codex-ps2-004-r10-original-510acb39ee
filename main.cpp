#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

struct Account {
  std::string user_id;
  std::string password;
  std::string user_name;
  int privilege = 0;
};

struct Book {
  std::string isbn;
  std::string name;
  std::string author;
  std::string keyword;
  long long price_cents = 0;
  int quantity = 0;
};

struct Session {
  std::string user_id;
  std::string selected_isbn;
};

struct FinanceRecord {
  long long income_cents = 0;
  long long expenditure_cents = 0;
};

struct OperationLog {
  std::string actor;
  std::string message;
};

bool IsVisibleAscii(char ch) { return ch >= 32 && ch <= 126; }

bool IsAsciiWord(const std::string &value) {
  if (value.empty() || value.size() > 30) return false;
  for (char ch : value) {
    if (!(std::isalnum(static_cast<unsigned char>(ch)) || ch == '_')) return false;
  }
  return true;
}

bool IsVisibleString(const std::string &value, size_t max_len) {
  if (value.empty() || value.size() > max_len) return false;
  for (char ch : value) {
    if (!IsVisibleAscii(ch)) return false;
  }
  return true;
}

bool IsQuotedContent(const std::string &value, size_t max_len) {
  if (value.empty() || value.size() > max_len) return false;
  for (char ch : value) {
    if (!IsVisibleAscii(ch) || ch == '"') return false;
  }
  return true;
}

std::string Trim(const std::string &line) {
  size_t left = 0;
  while (left < line.size() && line[left] == ' ') ++left;
  size_t right = line.size();
  while (right > left && line[right - 1] == ' ') --right;
  return line.substr(left, right - left);
}

bool Tokenize(const std::string &line, std::vector<std::string> &tokens) {
  tokens.clear();
  std::string current;
  bool in_quote = false;
  for (char ch : line) {
    if (ch == '"') {
      in_quote = !in_quote;
      current.push_back(ch);
      continue;
    }
    if (ch == ' ') {
      if (in_quote) {
        current.push_back(ch);
      } else if (!current.empty()) {
        tokens.push_back(current);
        current.clear();
      }
      continue;
    }
    if (!IsVisibleAscii(ch)) return false;
    current.push_back(ch);
  }
  if (in_quote) return false;
  if (!current.empty()) tokens.push_back(current);
  return true;
}

std::optional<std::string> ParseQuotedArgument(const std::string &token, const std::string &prefix) {
  if (token.rfind(prefix, 0) != 0) return std::nullopt;
  std::string value = token.substr(prefix.size());
  if (value.size() < 2 || value.front() != '"' || value.back() != '"') return std::nullopt;
  return value.substr(1, value.size() - 2);
}

std::vector<std::string> SplitKeywords(const std::string &keyword, bool &ok) {
  ok = true;
  std::vector<std::string> parts;
  std::string current;
  std::set<std::string> seen;
  for (char ch : keyword) {
    if (ch == '|') {
      if (current.empty() || seen.count(current)) {
        ok = false;
        return {};
      }
      seen.insert(current);
      parts.push_back(current);
      current.clear();
    } else {
      current.push_back(ch);
    }
  }
  if (current.empty() || seen.count(current)) {
    ok = false;
    return {};
  }
  parts.push_back(current);
  return parts;
}

std::optional<int> ParseNonNegativeInt(const std::string &value) {
  if (value.empty() || value.size() > 10) return std::nullopt;
  long long result = 0;
  for (char ch : value) {
    if (!std::isdigit(static_cast<unsigned char>(ch))) return std::nullopt;
    result = result * 10 + (ch - '0');
    if (result > 2147483647LL) return std::nullopt;
  }
  return static_cast<int>(result);
}

std::optional<long long> ParseMoneyCents(const std::string &value) {
  if (value.empty() || value.size() > 13) return std::nullopt;
  size_t dot = value.find('.');
  if (dot == std::string::npos || value.find('.', dot + 1) != std::string::npos) return std::nullopt;
  if (dot == 0 || dot + 3 != value.size()) return std::nullopt;
  long long integer_part = 0;
  for (size_t i = 0; i < dot; ++i) {
    char ch = value[i];
    if (!std::isdigit(static_cast<unsigned char>(ch))) return std::nullopt;
    integer_part = integer_part * 10 + (ch - '0');
  }
  if (!std::isdigit(static_cast<unsigned char>(value[dot + 1])) ||
      !std::isdigit(static_cast<unsigned char>(value[dot + 2]))) {
    return std::nullopt;
  }
  long long cents = integer_part * 100 + (value[dot + 1] - '0') * 10 + (value[dot + 2] - '0');
  return cents;
}

std::string FormatMoney(long long cents) {
  std::ostringstream out;
  out << (cents / 100) << '.' << std::setw(2) << std::setfill('0') << (cents % 100);
  return out.str();
}

class Bookstore {
 public:
  Bookstore() : db_file_("bookstore.db") { Load(); }

  void Run() {
    std::string line;
    while (std::getline(std::cin, line)) {
      if (!ProcessLine(line)) break;
    }
  }

 private:
  const std::string db_file_;
  std::map<std::string, Account> accounts_;
  std::map<std::string, Book> books_;
  std::unordered_map<std::string, std::set<std::string>> name_index_;
  std::unordered_map<std::string, std::set<std::string>> author_index_;
  std::unordered_map<std::string, std::set<std::string>> keyword_index_;
  std::vector<Session> sessions_;
  std::vector<FinanceRecord> finance_records_;
  std::vector<OperationLog> operation_logs_;

  [[nodiscard]] int CurrentPrivilege() const {
    if (sessions_.empty()) return 0;
    auto it = accounts_.find(sessions_.back().user_id);
    return it == accounts_.end() ? 0 : it->second.privilege;
  }

  [[nodiscard]] std::string CurrentUser() const {
    return sessions_.empty() ? std::string("guest") : sessions_.back().user_id;
  }

  void PrintInvalid() const { std::cout << "Invalid\n"; }

  void AppendJournalUser(const Account &account) {
    std::ofstream out(db_file_, std::ios::app);
    out << "USER " << std::quoted(account.user_id) << ' ' << std::quoted(account.password) << ' '
        << std::quoted(account.user_name) << ' ' << account.privilege << '\n';
  }

  void AppendJournalDeleteUser(const std::string &user_id) {
    std::ofstream out(db_file_, std::ios::app);
    out << "DELETE_USER " << std::quoted(user_id) << '\n';
  }

  void AppendJournalBook(const Book &book) {
    std::ofstream out(db_file_, std::ios::app);
    out << "BOOK " << std::quoted(book.isbn) << ' ' << std::quoted(book.name) << ' ' << std::quoted(book.author)
        << ' ' << std::quoted(book.keyword) << ' ' << book.price_cents << ' ' << book.quantity << '\n';
  }

  void AppendJournalFinance(long long income, long long expenditure) {
    std::ofstream out(db_file_, std::ios::app);
    out << "FINANCE " << income << ' ' << expenditure << '\n';
  }

  void AppendJournalOp(const std::string &actor, const std::string &message) {
    std::ofstream out(db_file_, std::ios::app);
    out << "OP " << std::quoted(actor) << ' ' << std::quoted(message) << '\n';
  }

  void AddToIndices(const Book &book) {
    if (!book.name.empty()) name_index_[book.name].insert(book.isbn);
    if (!book.author.empty()) author_index_[book.author].insert(book.isbn);
    if (!book.keyword.empty()) {
      bool ok = false;
      for (const auto &part : SplitKeywords(book.keyword, ok)) {
        keyword_index_[part].insert(book.isbn);
      }
    }
  }

  void RemoveFromIndices(const Book &book) {
    auto erase_from = [](auto &index, const std::string &key, const std::string &isbn) {
      auto it = index.find(key);
      if (it == index.end()) return;
      it->second.erase(isbn);
      if (it->second.empty()) index.erase(it);
    };
    if (!book.name.empty()) erase_from(name_index_, book.name, book.isbn);
    if (!book.author.empty()) erase_from(author_index_, book.author, book.isbn);
    if (!book.keyword.empty()) {
      bool ok = false;
      for (const auto &part : SplitKeywords(book.keyword, ok)) erase_from(keyword_index_, part, book.isbn);
    }
  }

  void UpsertBook(const Book &book) {
    auto it = books_.find(book.isbn);
    if (it != books_.end()) RemoveFromIndices(it->second);
    books_[book.isbn] = book;
    AddToIndices(book);
  }

  void Load() {
    std::ofstream reset(db_file_, std::ios::trunc);
    reset.close();
    Account root{"root", "sjtu", "root", 7};
    accounts_[root.user_id] = root;
    AppendJournalUser(root);
  }

  void RecordOperation(const std::string &message) {
    OperationLog log{CurrentUser(), message};
    operation_logs_.push_back(log);
    AppendJournalOp(log.actor, log.message);
  }

  bool EnsurePrivilege(int required) {
    if (CurrentPrivilege() < required) {
      PrintInvalid();
      return false;
    }
    return true;
  }

  void PrintBook(const Book &book) const {
    std::cout << book.isbn << '\t' << book.name << '\t' << book.author << '\t' << book.keyword << '\t'
              << FormatMoney(book.price_cents) << '\t' << book.quantity << '\n';
  }

  bool ProcessLine(const std::string &raw_line) {
    std::string line = Trim(raw_line);
    if (line.empty()) return true;
    std::vector<std::string> tokens;
    if (!Tokenize(line, tokens) || tokens.empty()) {
      PrintInvalid();
      return true;
    }

    const std::string &cmd = tokens[0];
    if (cmd == "quit" || cmd == "exit") {
      if (tokens.size() != 1) {
        PrintInvalid();
        return true;
      }
      return false;
    }
    if (cmd == "su") return HandleSu(tokens, line), true;
    if (cmd == "logout") return HandleLogout(tokens, line), true;
    if (cmd == "register") return HandleRegister(tokens, line), true;
    if (cmd == "passwd") return HandlePasswd(tokens, line), true;
    if (cmd == "useradd") return HandleUserAdd(tokens, line), true;
    if (cmd == "delete") return HandleDelete(tokens, line), true;
    if (cmd == "show") return HandleShow(tokens, line), true;
    if (cmd == "buy") return HandleBuy(tokens, line), true;
    if (cmd == "select") return HandleSelect(tokens, line), true;
    if (cmd == "modify") return HandleModify(tokens, line), true;
    if (cmd == "import") return HandleImport(tokens, line), true;
    if (cmd == "log") return HandleLog(tokens, line), true;
    if (cmd == "report") return HandleReport(tokens, line), true;
    PrintInvalid();
    return true;
  }

  void HandleSu(const std::vector<std::string> &tokens, const std::string &line) {
    if (tokens.size() != 2 && tokens.size() != 3) return PrintInvalid();
    const std::string &user_id = tokens[1];
    if (!IsAsciiWord(user_id)) return PrintInvalid();
    auto it = accounts_.find(user_id);
    if (it == accounts_.end()) return PrintInvalid();
    if (tokens.size() == 3) {
      if (!IsAsciiWord(tokens[2]) || it->second.password != tokens[2]) return PrintInvalid();
    } else if (CurrentPrivilege() <= it->second.privilege) {
      return PrintInvalid();
    }
    sessions_.push_back(Session{user_id, ""});
    RecordOperation(line);
  }

  void HandleLogout(const std::vector<std::string> &tokens, const std::string &line) {
    if (tokens.size() != 1 || !EnsurePrivilege(1)) return;
    if (sessions_.empty()) return PrintInvalid();
    RecordOperation(line);
    sessions_.pop_back();
  }

  void HandleRegister(const std::vector<std::string> &tokens, const std::string &line) {
    if (tokens.size() != 4) return PrintInvalid();
    Account account{tokens[1], tokens[2], tokens[3], 1};
    if (!IsAsciiWord(account.user_id) || !IsAsciiWord(account.password) || !IsVisibleString(account.user_name, 30)) return PrintInvalid();
    if (accounts_.count(account.user_id)) return PrintInvalid();
    accounts_[account.user_id] = account;
    AppendJournalUser(account);
    RecordOperation(line);
  }

  void HandlePasswd(const std::vector<std::string> &tokens, const std::string &line) {
    if (!EnsurePrivilege(1)) return;
    if (tokens.size() != 3 && tokens.size() != 4) return PrintInvalid();
    const std::string &user_id = tokens[1];
    if (!IsAsciiWord(user_id)) return PrintInvalid();
    auto it = accounts_.find(user_id);
    if (it == accounts_.end()) return PrintInvalid();
    if (tokens.size() == 3) {
      if (CurrentPrivilege() != 7 || !IsAsciiWord(tokens[2])) return PrintInvalid();
      it->second.password = tokens[2];
    } else {
      if (!IsAsciiWord(tokens[2]) || !IsAsciiWord(tokens[3])) return PrintInvalid();
      if (it->second.password != tokens[2]) return PrintInvalid();
      it->second.password = tokens[3];
    }
    AppendJournalUser(it->second);
    RecordOperation(line);
  }

  void HandleUserAdd(const std::vector<std::string> &tokens, const std::string &line) {
    if (!EnsurePrivilege(3)) return;
    if (tokens.size() != 5) return PrintInvalid();
    auto privilege = ParseNonNegativeInt(tokens[3]);
    Account account{tokens[1], tokens[2], tokens[4], privilege ? *privilege : -1};
    if (!IsAsciiWord(account.user_id) || !IsAsciiWord(account.password) || !IsVisibleString(account.user_name, 30) || !privilege) return PrintInvalid();
    if (!(account.privilege == 1 || account.privilege == 3)) return PrintInvalid();
    if (account.privilege >= CurrentPrivilege()) return PrintInvalid();
    if (accounts_.count(account.user_id)) return PrintInvalid();
    accounts_[account.user_id] = account;
    AppendJournalUser(account);
    RecordOperation(line);
  }

  void HandleDelete(const std::vector<std::string> &tokens, const std::string &line) {
    if (!EnsurePrivilege(7)) return;
    if (tokens.size() != 2 || !IsAsciiWord(tokens[1])) return PrintInvalid();
    auto it = accounts_.find(tokens[1]);
    if (it == accounts_.end()) return PrintInvalid();
    for (const auto &session : sessions_) {
      if (session.user_id == tokens[1]) return PrintInvalid();
    }
    accounts_.erase(it);
    AppendJournalDeleteUser(tokens[1]);
    RecordOperation(line);
  }

  void HandleShow(const std::vector<std::string> &tokens, const std::string &line) {
    if (tokens.size() >= 2 && tokens[1] == "finance") {
      return HandleShowFinance(tokens, line);
    }
    if (!EnsurePrivilege(1)) return;
    std::vector<std::string> result;
    if (tokens.size() == 1) {
      for (const auto &[isbn, _] : books_) result.push_back(isbn);
    } else if (tokens.size() == 2) {
      const std::string &token = tokens[1];
      if (token.rfind("-ISBN=", 0) == 0) {
        std::string isbn = token.substr(6);
        if (!IsVisibleString(isbn, 20)) return PrintInvalid();
        if (auto it = books_.find(isbn); it != books_.end()) result.push_back(isbn);
      } else if (auto value = ParseQuotedArgument(token, "-name=")) {
        if (!IsQuotedContent(*value, 60)) return PrintInvalid();
        if (auto it = name_index_.find(*value); it != name_index_.end()) result.assign(it->second.begin(), it->second.end());
      } else if (auto value = ParseQuotedArgument(token, "-author=")) {
        if (!IsQuotedContent(*value, 60)) return PrintInvalid();
        if (auto it = author_index_.find(*value); it != author_index_.end()) result.assign(it->second.begin(), it->second.end());
      } else if (auto value = ParseQuotedArgument(token, "-keyword=")) {
        if (!IsQuotedContent(*value, 60) || value->find('|') != std::string::npos) return PrintInvalid();
        if (auto it = keyword_index_.find(*value); it != keyword_index_.end()) result.assign(it->second.begin(), it->second.end());
      } else {
        return PrintInvalid();
      }
    } else {
      return PrintInvalid();
    }
    for (const auto &isbn : result) PrintBook(books_.at(isbn));
    if (result.empty()) std::cout << '\n';
    RecordOperation(line);
  }

  void HandleBuy(const std::vector<std::string> &tokens, const std::string &line) {
    if (!EnsurePrivilege(1)) return;
    if (tokens.size() != 3 || !IsVisibleString(tokens[1], 20)) return PrintInvalid();
    auto quantity = ParseNonNegativeInt(tokens[2]);
    if (!quantity || *quantity <= 0) return PrintInvalid();
    auto it = books_.find(tokens[1]);
    if (it == books_.end() || it->second.quantity < *quantity) return PrintInvalid();
    it->second.quantity -= *quantity;
    long long total = it->second.price_cents * (*quantity);
    AppendJournalBook(it->second);
    finance_records_.push_back(FinanceRecord{total, 0});
    AppendJournalFinance(total, 0);
    std::cout << FormatMoney(total) << '\n';
    RecordOperation(line);
  }

  void HandleSelect(const std::vector<std::string> &tokens, const std::string &line) {
    if (!EnsurePrivilege(3)) return;
    if (tokens.size() != 2 || !IsVisibleString(tokens[1], 20)) return PrintInvalid();
    if (!books_.count(tokens[1])) {
      Book book;
      book.isbn = tokens[1];
      books_[book.isbn] = book;
      AppendJournalBook(book);
    }
    sessions_.back().selected_isbn = tokens[1];
    RecordOperation(line);
  }

  void HandleModify(const std::vector<std::string> &tokens, const std::string &line) {
    if (!EnsurePrivilege(3)) return;
    if (tokens.size() < 2) return PrintInvalid();
    if (sessions_.empty() || sessions_.back().selected_isbn.empty()) return PrintInvalid();
    auto original_it = books_.find(sessions_.back().selected_isbn);
    if (original_it == books_.end()) return PrintInvalid();

    Book updated = original_it->second;
    bool has_isbn = false, has_name = false, has_author = false, has_keyword = false, has_price = false;

    for (size_t i = 1; i < tokens.size(); ++i) {
      const std::string &token = tokens[i];
      if (token.rfind("-ISBN=", 0) == 0) {
        if (has_isbn) return PrintInvalid();
        has_isbn = true;
        std::string isbn = token.substr(6);
        if (!IsVisibleString(isbn, 20) || isbn == original_it->second.isbn || (books_.count(isbn) && isbn != original_it->second.isbn)) return PrintInvalid();
        updated.isbn = isbn;
      } else if (auto value = ParseQuotedArgument(token, "-name=")) {
        if (has_name || !IsQuotedContent(*value, 60)) return PrintInvalid();
        has_name = true;
        updated.name = *value;
      } else if (auto value = ParseQuotedArgument(token, "-author=")) {
        if (has_author || !IsQuotedContent(*value, 60)) return PrintInvalid();
        has_author = true;
        updated.author = *value;
      } else if (auto value = ParseQuotedArgument(token, "-keyword=")) {
        if (has_keyword || !IsQuotedContent(*value, 60)) return PrintInvalid();
        bool ok = false;
        SplitKeywords(*value, ok);
        if (!ok) return PrintInvalid();
        has_keyword = true;
        updated.keyword = *value;
      } else if (token.rfind("-price=", 0) == 0) {
        if (has_price) return PrintInvalid();
        auto cents = ParseMoneyCents(token.substr(7));
        if (!cents) return PrintInvalid();
        has_price = true;
        updated.price_cents = *cents;
      } else {
        return PrintInvalid();
      }
    }

    std::string old_isbn = original_it->second.isbn;
    if (updated.isbn != old_isbn) {
      RemoveFromIndices(original_it->second);
      books_.erase(original_it);
      books_[updated.isbn] = updated;
      AddToIndices(updated);
      for (auto &session : sessions_) {
        if (session.selected_isbn == old_isbn) session.selected_isbn = updated.isbn;
      }
    } else {
      RemoveFromIndices(original_it->second);
      original_it = books_.find(updated.isbn);
      original_it->second = updated;
      AddToIndices(original_it->second);
    }
    AppendJournalBook(updated);
    RecordOperation(line);
  }

  void HandleImport(const std::vector<std::string> &tokens, const std::string &line) {
    if (!EnsurePrivilege(3)) return;
    if (tokens.size() != 3) return PrintInvalid();
    if (sessions_.empty() || sessions_.back().selected_isbn.empty()) return PrintInvalid();
    auto quantity = ParseNonNegativeInt(tokens[1]);
    auto total_cost = ParseMoneyCents(tokens[2]);
    if (!quantity || *quantity <= 0 || !total_cost || *total_cost <= 0) return PrintInvalid();
    auto it = books_.find(sessions_.back().selected_isbn);
    if (it == books_.end()) return PrintInvalid();
    it->second.quantity += *quantity;
    AppendJournalBook(it->second);
    finance_records_.push_back(FinanceRecord{0, *total_cost});
    AppendJournalFinance(0, *total_cost);
    RecordOperation(line);
  }

  void HandleShowFinance(const std::vector<std::string> &tokens, const std::string &line) {
    if (!EnsurePrivilege(7)) return;
    if (tokens.size() != 2 && tokens.size() != 3) return PrintInvalid();
    int count = static_cast<int>(finance_records_.size());
    if (tokens.size() == 3) {
      auto parsed = ParseNonNegativeInt(tokens[2]);
      if (!parsed) return PrintInvalid();
      count = *parsed;
      if (count > static_cast<int>(finance_records_.size())) return PrintInvalid();
    }
    if (count == 0) {
      std::cout << '\n';
      RecordOperation(line);
      return;
    }
    long long income = 0;
    long long expenditure = 0;
    int start = tokens.size() == 2 ? 0 : static_cast<int>(finance_records_.size()) - count;
    for (int i = start; i < static_cast<int>(finance_records_.size()); ++i) {
      income += finance_records_[i].income_cents;
      expenditure += finance_records_[i].expenditure_cents;
    }
    std::cout << "+ " << FormatMoney(income) << " - " << FormatMoney(expenditure) << '\n';
    RecordOperation(line);
  }

  void HandleLog(const std::vector<std::string> &tokens, const std::string &line) {
    if (!EnsurePrivilege(7)) return;
    if (tokens.size() != 1) return PrintInvalid();
    for (const auto &entry : operation_logs_) {
      std::cout << '[' << entry.actor << "] " << entry.message << '\n';
    }
    for (const auto &record : finance_records_) {
      std::cout << "[finance] + " << FormatMoney(record.income_cents) << " - " << FormatMoney(record.expenditure_cents) << '\n';
    }
    if (operation_logs_.empty() && finance_records_.empty()) std::cout << '\n';
    RecordOperation(line);
  }

  void HandleReport(const std::vector<std::string> &tokens, const std::string &line) {
    if (!EnsurePrivilege(7)) return;
    if (tokens.size() != 2) return PrintInvalid();
    if (tokens[1] == "finance") {
      long long income = 0;
      long long expenditure = 0;
      for (const auto &record : finance_records_) {
        income += record.income_cents;
        expenditure += record.expenditure_cents;
      }
      std::cout << "finance report\n";
      std::cout << "income " << FormatMoney(income) << '\n';
      std::cout << "expenditure " << FormatMoney(expenditure) << '\n';
      std::cout << "transactions " << finance_records_.size() << '\n';
      RecordOperation(line);
      return;
    }
    if (tokens[1] == "employee") {
      std::map<std::string, int> counts;
      for (const auto &entry : operation_logs_) {
        if (auto it = accounts_.find(entry.actor); it != accounts_.end() && it->second.privilege >= 3) ++counts[entry.actor];
      }
      std::cout << "employee report\n";
      for (const auto &[user, count] : counts) {
        std::cout << user << ' ' << count << '\n';
      }
      if (counts.empty()) std::cout << "none\n";
      RecordOperation(line);
      return;
    }
    PrintInvalid();
  }
};

}  // namespace

int main() {
  std::ios::sync_with_stdio(false);
  std::cin.tie(nullptr);

  Bookstore bookstore;
  bookstore.Run();
  return 0;
}
