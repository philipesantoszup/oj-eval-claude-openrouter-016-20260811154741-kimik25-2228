#include <iostream>
#include <cstring>
#include <vector>
#include <algorithm>
#include <string>
#include <fstream>
#include <cstdio>

using namespace std;

// B+ Tree file-based implementation
// Each node is stored in a fixed-size block

const char* DATA_FILE = "database.bpt";
const int MAX_KEYS = 20;  // Order of B+ tree
const int MAX_VALUES = 20; // Max values per key in leaf
const int MAX_INDEX_LEN = 64;

// Node types
const int NODE_TYPE_LEAF = 1;
const int NODE_TYPE_INTERNAL = 2;

struct KeyValue {
    char index[MAX_INDEX_LEN + 1];
    int value;

    KeyValue() {
        memset(index, 0, sizeof(index));
        value = 0;
    }

    bool operator<(const KeyValue& other) const {
        int cmp = strcmp(index, other.index);
        if (cmp != 0) return cmp < 0;
        return value < other.value;
    }

    bool operator==(const KeyValue& other) const {
        return strcmp(index, other.index) == 0 && value == other.value;
    }
};

// Node structure for both leaf and internal nodes
struct Node {
    int type;           // 1 = leaf, 2 = internal
    int numKeys;        // Number of keys
    int parent;         // Parent node offset (-1 if root)
    int next;           // Next sibling offset (-1 if none, for leaf only)
    KeyValue keys[MAX_KEYS + 1];  // Keys (and values for leaf)
    int children[MAX_KEYS + 2];   // Child pointers (for internal nodes)

    Node() {
        type = NODE_TYPE_LEAF;
        numKeys = 0;
        parent = -1;
        next = -1;
        memset(children, -1, sizeof(children));
    }
};

const int BLOCK_SIZE = sizeof(Node);

class BPlusTree {
private:
    fstream file;
    int rootOffset;
    bool fileExists;

    // Read node from file at given offset
    Node readNode(int offset) {
        Node node;
        if (offset < 0) return node;
        file.seekg(offset, ios::beg);
        file.read(reinterpret_cast<char*>(&node), sizeof(Node));
        return node;
    }

    // Write node to file at given offset
    void writeNode(int offset, const Node& node) {
        file.seekp(offset, ios::beg);
        file.write(reinterpret_cast<const char*>(&node), sizeof(Node));
        file.flush();
    }

    // Allocate new node at end of file
    int allocateNode() {
        file.seekp(0, ios::end);
        int offset = file.tellp();
        if (offset < 0) offset = 0;
        Node node;
        writeNode(offset, node);
        return offset;
    }

    // Find the leaf node where key should be inserted
    int findLeaf(const char* index) {
        if (rootOffset < 0) return -1;

        Node node = readNode(rootOffset);
        int offset = rootOffset;

        while (node.type == NODE_TYPE_INTERNAL) {
            int i = 0;
            while (i < node.numKeys && strcmp(index, node.keys[i].index) >= 0) {
                i++;
            }
            offset = node.children[i];
            if (offset < 0) break;
            node = readNode(offset);
        }

        return offset;
    }

    // Split a leaf node
    void splitLeaf(int leafOffset, Node& leaf) {
        int mid = leaf.numKeys / 2;

        // Create new leaf node
        int newOffset = allocateNode();
        Node newLeaf;
        newLeaf.type = NODE_TYPE_LEAF;
        newLeaf.numKeys = leaf.numKeys - mid;
        newLeaf.parent = leaf.parent;
        newLeaf.next = leaf.next;

        // Copy second half to new leaf
        for (int i = 0; i < newLeaf.numKeys; i++) {
            newLeaf.keys[i] = leaf.keys[mid + i];
        }

        leaf.numKeys = mid;
        leaf.next = newOffset;

        // Write both nodes
        writeNode(leafOffset, leaf);
        writeNode(newOffset, newLeaf);

        // Insert separator into parent
        KeyValue separator = newLeaf.keys[0];
        insertInternal(leaf.parent, separator, leafOffset, newOffset);
    }

    // Split an internal node
    void splitInternal(int nodeOffset, Node& node) {
        int mid = node.numKeys / 2;
        KeyValue midKey = node.keys[mid];

        // Create new internal node
        int newOffset = allocateNode();
        Node newNode;
        newNode.type = NODE_TYPE_INTERNAL;
        newNode.numKeys = node.numKeys - mid - 1;
        newNode.parent = node.parent;

        // Copy second half (excluding mid key) to new node
        for (int i = 0; i < newNode.numKeys; i++) {
            newNode.keys[i] = node.keys[mid + 1 + i];
        }
        for (int i = 0; i <= newNode.numKeys; i++) {
            newNode.children[i] = node.children[mid + 1 + i];
        }

        node.numKeys = mid;

        // Write both nodes
        writeNode(nodeOffset, node);
        writeNode(newOffset, newNode);

        // Update children's parent pointers
        for (int i = 0; i <= newNode.numKeys; i++) {
            if (newNode.children[i] >= 0) {
                Node child = readNode(newNode.children[i]);
                child.parent = newOffset;
                writeNode(newNode.children[i], child);
            }
        }

        // Insert mid key into parent
        insertInternal(node.parent, midKey, nodeOffset, newOffset);
    }

    // Insert into internal node after split
    void insertInternal(int parentOffset, const KeyValue& key, int leftChild, int rightChild) {
        if (parentOffset < 0) {
            // Create new root
            int newRootOffset = allocateNode();
            Node newRoot;
            newRoot.type = NODE_TYPE_INTERNAL;
            newRoot.numKeys = 1;
            newRoot.keys[0] = key;
            newRoot.children[0] = leftChild;
            newRoot.children[1] = rightChild;
            newRoot.parent = -1;

            writeNode(newRootOffset, newRoot);

            // Update children's parent pointers
            Node left = readNode(leftChild);
            left.parent = newRootOffset;
            writeNode(leftChild, left);

            Node right = readNode(rightChild);
            right.parent = newRootOffset;
            writeNode(rightChild, right);

            rootOffset = newRootOffset;
            return;
        }

        Node parent = readNode(parentOffset);

        // Find position to insert
        int pos = 0;
        while (pos < parent.numKeys && strcmp(key.index, parent.keys[pos].index) >= 0) {
            pos++;
        }

        // Shift keys and children
        for (int i = parent.numKeys; i > pos; i--) {
            parent.keys[i] = parent.keys[i - 1];
        }
        for (int i = parent.numKeys + 1; i > pos + 1; i--) {
            parent.children[i] = parent.children[i - 1];
        }

        parent.keys[pos] = key;
        parent.children[pos + 1] = rightChild;
        parent.numKeys++;

        // Update right child's parent
        Node right = readNode(rightChild);
        right.parent = parentOffset;
        writeNode(rightChild, right);

        if (parent.numKeys > MAX_KEYS) {
            splitInternal(parentOffset, parent);
        } else {
            writeNode(parentOffset, parent);
        }
    }

public:
    BPlusTree() {
        rootOffset = -1;
        fileExists = false;
    }

    ~BPlusTree() {
        if (file.is_open()) {
            file.close();
        }
    }

    void open() {
        // Check if file exists
        ifstream testFile(DATA_FILE);
        fileExists = testFile.good();
        testFile.close();

        if (fileExists) {
            // Open existing file
            file.open(DATA_FILE, ios::in | ios::out | ios::binary);
            file.seekg(0, ios::beg);
            file.read(reinterpret_cast<char*>(&rootOffset), sizeof(int));
        } else {
            // Create new file
            file.open(DATA_FILE, ios::in | ios::out | ios::binary | ios::trunc);
            rootOffset = -1;
            file.write(reinterpret_cast<const char*>(&rootOffset), sizeof(int));
            file.flush();
        }
    }

    void insert(const char* index, int value) {
        KeyValue kv;
        strncpy(kv.index, index, MAX_INDEX_LEN);
        kv.index[MAX_INDEX_LEN] = '\0';
        kv.value = value;

        if (rootOffset < 0) {
            // Create first leaf node
            rootOffset = allocateNode();
            Node root;
            root.type = NODE_TYPE_LEAF;
            root.numKeys = 1;
            root.keys[0] = kv;
            root.parent = -1;
            root.next = -1;
            writeNode(rootOffset, root);

            // Update root pointer in file
            file.seekp(0, ios::beg);
            file.write(reinterpret_cast<const char*>(&rootOffset), sizeof(int));
            file.flush();
            return;
        }

        int leafOffset = findLeaf(index);
        Node leaf = readNode(leafOffset);

        // Check for duplicate
        for (int i = 0; i < leaf.numKeys; i++) {
            if (strcmp(leaf.keys[i].index, index) == 0 && leaf.keys[i].value == value) {
                return; // Duplicate, do nothing
            }
        }

        // Find position to insert (keep sorted by index, then value)
        int pos = 0;
        while (pos < leaf.numKeys) {
            int cmp = strcmp(index, leaf.keys[pos].index);
            if (cmp < 0 || (cmp == 0 && value < leaf.keys[pos].value)) {
                break;
            }
            pos++;
        }

        // Shift and insert
        for (int i = leaf.numKeys; i > pos; i--) {
            leaf.keys[i] = leaf.keys[i - 1];
        }
        leaf.keys[pos] = kv;
        leaf.numKeys++;

        if (leaf.numKeys > MAX_KEYS) {
            splitLeaf(leafOffset, leaf);
        } else {
            writeNode(leafOffset, leaf);
        }
    }

    void remove(const char* index, int value) {
        if (rootOffset < 0) return;

        int leafOffset = findLeaf(index);
        Node leaf = readNode(leafOffset);

        // Find and remove the key-value pair
        for (int i = 0; i < leaf.numKeys; i++) {
            if (strcmp(leaf.keys[i].index, index) == 0 && leaf.keys[i].value == value) {
                // Shift remaining keys
                for (int j = i; j < leaf.numKeys - 1; j++) {
                    leaf.keys[j] = leaf.keys[j + 1];
                }
                leaf.numKeys--;
                writeNode(leafOffset, leaf);
                return;
            }
        }
        // Not found, do nothing
    }

    vector<int> find(const char* index) {
        vector<int> result;

        if (rootOffset < 0) return result;

        int leafOffset = findLeaf(index);

        // Traverse leaf nodes to find all matching keys
        while (leafOffset >= 0) {
            Node leaf = readNode(leafOffset);
            bool found = false;

            for (int i = 0; i < leaf.numKeys; i++) {
                int cmp = strcmp(leaf.keys[i].index, index);
                if (cmp == 0) {
                    result.push_back(leaf.keys[i].value);
                    found = true;
                } else if (cmp > 0) {
                    // Past the keys we're looking for
                    break;
                }
            }

            // Check if we need to check next leaf (if last key was <= index)
            if (leaf.numKeys > 0 && strcmp(leaf.keys[leaf.numKeys - 1].index, index) < 0) {
                leafOffset = leaf.next;
            } else {
                break;
            }
        }

        sort(result.begin(), result.end());
        return result;
    }
};

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);

    BPlusTree tree;
    tree.open();

    int n;
    cin >> n;

    string cmd;
    for (int i = 0; i < n; i++) {
        cin >> cmd;

        if (cmd == "insert") {
            string index;
            int value;
            cin >> index >> value;
            tree.insert(index.c_str(), value);
        } else if (cmd == "delete") {
            string index;
            int value;
            cin >> index >> value;
            tree.remove(index.c_str(), value);
        } else if (cmd == "find") {
            string index;
            cin >> index;
            vector<int> values = tree.find(index.c_str());

            if (values.empty()) {
                cout << "null\n";
            } else {
                for (size_t j = 0; j < values.size(); j++) {
                    if (j > 0) cout << " ";
                    cout << values[j];
                }
                cout << "\n";
            }
        }
    }

    return 0;
}
