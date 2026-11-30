#!/usr/bin/env python
from flask import Flask, request, jsonify, Response

app = Flask(__name__)

@app.route('/get', methods=['GET'])
def get_route():
    # Get query parameters
    params = request.args
    # Get headers
    headers = dict(request.headers)
    # Get cookies
    cookies = request.cookies
    # Prepare response
    response_data = {
        'method': 'GET',
        'params': params.to_dict(),
        'headers': headers,
        'cookies': cookies
    }
    return jsonify(response_data), 200

@app.route('/timeout_test', methods=['GET'])
def timeout_test():
    import time
    time.sleep(5)
    return jsonify({'message': 'success'}), 200

@app.route('/stream', methods=['GET'])
def stream_route():
    def generate():
        for i in range(5):
            yield f"chunk-{i}\n"
    return Response(generate(), mimetype='text/plain')

@app.route('/sse', methods=['GET', 'POST'])
def sse_route():
    def generate():
        yield "event: start\nid: 1\nretry: 1500\ndata: hello\n\n"
        yield ": comment\n\n"
        yield "data: line1\rdata: line2\r\n\r\n"
        yield "data: [DONE]\n\n"
    return Response(generate(), mimetype='text/event-stream')

@app.route('/sse_error', methods=['GET'])
def sse_error_route():
    return jsonify({'error': 'bad request'}), 400

@app.route('/idle_stream', methods=['GET'])
def idle_stream_route():
    import time
    chunks = int(request.args.get('chunks', 2))
    delay = float(request.args.get('delay', 2.0))

    def generate():
        for i in range(chunks):
            yield f"chunk-{i}\n"
            if i + 1 < chunks:
                time.sleep(delay)

    return Response(generate(), mimetype='text/plain')

@app.route('/post', methods=['POST'])
def post_route():
    # Handle JSON data
    if request.is_json:
        data = request.get_json()
    else:
        data = request.form.to_dict()
    # Handle files
    files = request.files
    file_data = {}
    for key, file in files.items():
        file_data[key] = file.filename
    # Prepare response
    response_data = {
        'method': 'POST',
        'data': data,
        'files': file_data,
        'headers': dict(request.headers)
    }
    return jsonify(response_data), 200

@app.route('/put', methods=['PUT'])
def put_route():
    # Handle raw data
    raw_data = request.data.decode('utf-8')
    # Prepare response
    response_data = {
        'method': 'PUT',
        'raw_data': raw_data,
        'headers': dict(request.headers)
    }
    return jsonify(response_data), 200

@app.route('/patch', methods=['PATCH'])
def patch_route():
    # Handle form data
    form_data = request.form.to_dict()
    # Prepare response
    response_data = {
        'method': 'PATCH',
        'form_data': form_data,
        'headers': dict(request.headers)
    }
    return jsonify(response_data), 200

@app.route('/delete', methods=['DELETE'])
def delete_route():
    # Prepare response
    response_data = {
        'method': 'DELETE',
        'message': 'DELETE request received'
    }
    return jsonify(response_data), 200

if __name__ == '__main__':
    app.run(debug=True)